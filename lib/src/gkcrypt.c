// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <chiaki/gkcrypt.h>
#include <chiaki/session.h>

#include <string.h>
#include <assert.h>
#include <limits.h>

#ifdef CHIAKI_LIB_ENABLE_MBEDTLS
#include "mbedtls/aes.h"
#include "mbedtls/md.h"
#include "mbedtls/gcm.h"
#include "mbedtls/sha256.h"
#else
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/sha.h>
#endif

#include "utils.h"

#define KEY_BUF_CHUNK_SIZE 0x1000
#define KEY_BUF_BATCH_MAX_CHUNKS 0x10
#define KEY_BUF_BATCH_MAX_SIZE (KEY_BUF_CHUNK_SIZE * KEY_BUF_BATCH_MAX_CHUNKS) // 64KB
#define DECRYPT_STACK_BUF_SIZE 2048

static ChiakiErrorCode gkcrypt_gen_key_iv(ChiakiGKCrypt *gkcrypt, uint8_t index, const uint8_t *handshake_key, const uint8_t *ecdh_secret);

static void *gkcrypt_thread_func(void *user);

#ifndef CHIAKI_LIB_ENABLE_MBEDTLS
static EVP_CIPHER_CTX *gkcrypt_create_ecb_ctx(const uint8_t *key)
{
	EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
	if(!ctx)
		return NULL;

	if(!EVP_EncryptInit_ex(ctx, EVP_aes_128_ecb(), NULL, key, NULL))
	{
		EVP_CIPHER_CTX_free(ctx);
		return NULL;
	}

	if(!EVP_CIPHER_CTX_set_padding(ctx, 0))
	{
		EVP_CIPHER_CTX_free(ctx);
		return NULL;
	}

	return ctx;
}

static EVP_CIPHER_CTX *gkcrypt_create_gmac_ctx(void)
{
	EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
	if(!ctx)
		return NULL;

	if(!EVP_CipherInit_ex(ctx, EVP_aes_128_gcm(), NULL, NULL, NULL, 1))
	{
		EVP_CIPHER_CTX_free(ctx);
		return NULL;
	}

	if(!EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, CHIAKI_GKCRYPT_BLOCK_SIZE, NULL))
	{
		EVP_CIPHER_CTX_free(ctx);
		return NULL;
	}

	return ctx;
}
#endif

CHIAKI_EXPORT ChiakiErrorCode chiaki_gkcrypt_init(ChiakiGKCrypt *gkcrypt, ChiakiLog *log, size_t key_buf_chunks, uint8_t index, const uint8_t *handshake_key, const uint8_t *ecdh_secret)
{
	gkcrypt->log = log;
	gkcrypt->index = index;

	gkcrypt->key_buf = NULL;
	gkcrypt->key_buf_size = (uint64_t)key_buf_chunks * KEY_BUF_CHUNK_SIZE;
	gkcrypt->key_buf_populated = 0;
	gkcrypt->key_buf_key_pos_min = 0;
	gkcrypt->key_buf_start_offset = 0;
	gkcrypt->last_key_pos = 0;
	gkcrypt->key_buf_thread_stop = false;

#ifndef CHIAKI_LIB_ENABLE_MBEDTLS
	gkcrypt->key_stream_ctx = NULL;
	gkcrypt->key_stream_thread_ctx = NULL;
	gkcrypt->gmac_ctx = NULL;
	gkcrypt->gmac_ctx_key_set = false;
	gkcrypt->ctx_mutexes_init = false;
#endif

	ChiakiErrorCode err;
	if(gkcrypt->key_buf_size)
	{
		gkcrypt->key_buf = chiaki_aligned_alloc(KEY_BUF_CHUNK_SIZE, (size_t)gkcrypt->key_buf_size);
		if(!gkcrypt->key_buf)
		{
			err = CHIAKI_ERR_MEMORY;
			goto error;
		}

		err = chiaki_mutex_init(&gkcrypt->key_buf_mutex, false);
		if(err != CHIAKI_ERR_SUCCESS)
			goto error_key_buf;

		err = chiaki_cond_init(&gkcrypt->key_buf_cond);
		if(err != CHIAKI_ERR_SUCCESS)
			goto error_key_buf_mutex;
	}

	err = gkcrypt_gen_key_iv(gkcrypt, index, handshake_key, ecdh_secret);
	if(err != CHIAKI_ERR_SUCCESS)
	{
		CHIAKI_LOGE(gkcrypt->log, "GKCrypt failed to generate key and IV");
		goto error_key_buf_cond;
	}

	chiaki_gkcrypt_gen_gmac_key(0, gkcrypt->key_base, gkcrypt->iv, gkcrypt->key_gmac_base);
	gkcrypt->key_gmac_index_current = 0;
	memcpy(gkcrypt->key_gmac_current, gkcrypt->key_gmac_base, sizeof(gkcrypt->key_gmac_current));

#ifndef CHIAKI_LIB_ENABLE_MBEDTLS
	err = chiaki_mutex_init(&gkcrypt->key_stream_ctx_mutex, false);
	if(err != CHIAKI_ERR_SUCCESS)
		goto error_key_buf_cond;

	err = chiaki_mutex_init(&gkcrypt->gmac_ctx_mutex, false);
	if(err != CHIAKI_ERR_SUCCESS)
		goto error_key_stream_ctx_mutex;

	gkcrypt->ctx_mutexes_init = true;

	gkcrypt->key_stream_ctx = gkcrypt_create_ecb_ctx(gkcrypt->key_base);
	if(!gkcrypt->key_stream_ctx)
	{
		err = CHIAKI_ERR_MEMORY;
		goto error_crypto_ctxs;
	}

	if(gkcrypt->key_buf)
	{
		gkcrypt->key_stream_thread_ctx = gkcrypt_create_ecb_ctx(gkcrypt->key_base);
		if(!gkcrypt->key_stream_thread_ctx)
		{
			err = CHIAKI_ERR_MEMORY;
			goto error_crypto_ctxs;
		}
	}

	gkcrypt->gmac_ctx = gkcrypt_create_gmac_ctx();
	if(!gkcrypt->gmac_ctx)
	{
		err = CHIAKI_ERR_MEMORY;
		goto error_crypto_ctxs;
	}
#endif

	if(gkcrypt->key_buf)
	{
		err = chiaki_thread_create(&gkcrypt->key_buf_thread, gkcrypt_thread_func, gkcrypt);
		if(err != CHIAKI_ERR_SUCCESS)
			goto error_crypto_ctxs;

		chiaki_thread_set_name(&gkcrypt->key_buf_thread, "Chiaki GKCrypt");
	}

	return CHIAKI_ERR_SUCCESS;

error_crypto_ctxs:
#ifndef CHIAKI_LIB_ENABLE_MBEDTLS
	EVP_CIPHER_CTX_free(gkcrypt->gmac_ctx);
	gkcrypt->gmac_ctx = NULL;
	EVP_CIPHER_CTX_free(gkcrypt->key_stream_thread_ctx);
	gkcrypt->key_stream_thread_ctx = NULL;
	EVP_CIPHER_CTX_free(gkcrypt->key_stream_ctx);
	gkcrypt->key_stream_ctx = NULL;
	gkcrypt->ctx_mutexes_init = false;
	chiaki_mutex_fini(&gkcrypt->gmac_ctx_mutex);
error_key_stream_ctx_mutex:
	chiaki_mutex_fini(&gkcrypt->key_stream_ctx_mutex);
#endif
error_key_buf_cond:
	if(gkcrypt->key_buf)
		chiaki_cond_fini(&gkcrypt->key_buf_cond);
error_key_buf_mutex:
	if(gkcrypt->key_buf)
		chiaki_mutex_fini(&gkcrypt->key_buf_mutex);
error_key_buf:
	if(gkcrypt->key_buf)
	{
		chiaki_aligned_free(gkcrypt->key_buf);
		gkcrypt->key_buf = NULL;
	}
error:
	return err;
}

CHIAKI_EXPORT void chiaki_gkcrypt_fini(ChiakiGKCrypt *gkcrypt)
{
	if(gkcrypt->key_buf)
	{
		chiaki_mutex_lock(&gkcrypt->key_buf_mutex);
		gkcrypt->key_buf_thread_stop = true;
		chiaki_mutex_unlock(&gkcrypt->key_buf_mutex);
		chiaki_cond_signal(&gkcrypt->key_buf_cond);
		chiaki_thread_join(&gkcrypt->key_buf_thread, NULL);
		chiaki_cond_fini(&gkcrypt->key_buf_cond);
		chiaki_mutex_fini(&gkcrypt->key_buf_mutex);
		chiaki_aligned_free(gkcrypt->key_buf);
		gkcrypt->key_buf = NULL;
	}
#ifndef CHIAKI_LIB_ENABLE_MBEDTLS
	EVP_CIPHER_CTX_free(gkcrypt->gmac_ctx);
	gkcrypt->gmac_ctx = NULL;
	EVP_CIPHER_CTX_free(gkcrypt->key_stream_thread_ctx);
	gkcrypt->key_stream_thread_ctx = NULL;
	EVP_CIPHER_CTX_free(gkcrypt->key_stream_ctx);
	gkcrypt->key_stream_ctx = NULL;
	gkcrypt->gmac_ctx_key_set = false;
	if(gkcrypt->ctx_mutexes_init)
	{
		chiaki_mutex_fini(&gkcrypt->gmac_ctx_mutex);
		chiaki_mutex_fini(&gkcrypt->key_stream_ctx_mutex);
		gkcrypt->ctx_mutexes_init = false;
	}
#endif
}

static ChiakiErrorCode gkcrypt_gen_key_iv(ChiakiGKCrypt *gkcrypt, uint8_t index, const uint8_t *handshake_key, const uint8_t *ecdh_secret)
{
	uint8_t data[3 + CHIAKI_HANDSHAKE_KEY_SIZE + 2];
	data[0] = 1;
	data[1] = index;
	data[2] = 0;
	memcpy(data + 3, handshake_key, CHIAKI_HANDSHAKE_KEY_SIZE);
	data[3 + CHIAKI_HANDSHAKE_KEY_SIZE + 0] = 1;
	data[3 + CHIAKI_HANDSHAKE_KEY_SIZE + 1] = 0;

	uint8_t hmac[CHIAKI_GKCRYPT_BLOCK_SIZE*2];
	size_t hmac_size = sizeof(hmac);
#ifdef CHIAKI_LIB_ENABLE_MBEDTLS
	mbedtls_md_context_t ctx;
	mbedtls_md_init(&ctx);

	if(mbedtls_md_setup(&ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1) != 0)
	{
		mbedtls_md_free(&ctx);
		return CHIAKI_ERR_UNKNOWN;
	}

	if(mbedtls_md_hmac_starts(&ctx, ecdh_secret, CHIAKI_ECDH_SECRET_SIZE) != 0)
	{
		mbedtls_md_free(&ctx);
		return CHIAKI_ERR_UNKNOWN;
	}

	if(mbedtls_md_hmac_update(&ctx, data, sizeof(data)) != 0)
	{
		mbedtls_md_free(&ctx);
		return CHIAKI_ERR_UNKNOWN;
	}

	if(mbedtls_md_hmac_finish(&ctx, hmac) != 0)
	{
		mbedtls_md_free(&ctx);
		return CHIAKI_ERR_UNKNOWN;
	}

	mbedtls_md_free(&ctx);

#else
	if(!HMAC(EVP_sha256(), ecdh_secret, CHIAKI_ECDH_SECRET_SIZE, data, sizeof(data), hmac, (unsigned int *)&hmac_size))
		return CHIAKI_ERR_UNKNOWN;

#endif
	assert(hmac_size == sizeof(hmac));

	memcpy(gkcrypt->key_base, hmac, CHIAKI_GKCRYPT_BLOCK_SIZE);
	memcpy(gkcrypt->iv, hmac + CHIAKI_GKCRYPT_BLOCK_SIZE, CHIAKI_GKCRYPT_BLOCK_SIZE);

	return CHIAKI_ERR_SUCCESS;
}

static inline void counter_add(uint8_t *out, const uint8_t *base, uint64_t v)
{
	size_t i=0;
	do
	{
		uint64_t r = base[i] + v;
		out[i] = (uint8_t)(r & 0xff);
		v = r >> 8;
		i++;
	} while(i<CHIAKI_GKCRYPT_BLOCK_SIZE && v);

	if(i < CHIAKI_GKCRYPT_BLOCK_SIZE)
		memcpy(out + i, base + i, CHIAKI_GKCRYPT_BLOCK_SIZE - i);
}

CHIAKI_EXPORT void chiaki_gkcrypt_gen_gmac_key(uint64_t index, const uint8_t *key_base, const uint8_t *iv, uint8_t *key_out)
{
	uint8_t data[0x20];
	memcpy(data, key_base, 0x10);
	counter_add(data + 0x10, iv, index * CHIAKI_GKCRYPT_GMAC_KEY_REFRESH_IV_OFFSET);
	uint8_t md[0x20];
#ifdef CHIAKI_LIB_ENABLE_MBEDTLS
	// last param
	// is224 Determines which function to use.
	// This must be either 0 for SHA-256, or 1 for SHA-224.
	
	//https://github.com/Mbed-TLS/mbedtls/blob/0cc68601e6f602ae909fd701217a885396cdcee9/docs/3.0-migration-guide.md?plain=1#L346
	// mbedtls_sha256_ret -> mbedtls_sha256
	mbedtls_sha256(data, sizeof(data), md, 0);
#else
	SHA256(data, 0x20, md);
#endif
	xor_bytes(md, md + 0x10, 0x10);
	memcpy(key_out, md, CHIAKI_GKCRYPT_BLOCK_SIZE);
}

CHIAKI_EXPORT void chiaki_gkcrypt_gen_new_gmac_key(ChiakiGKCrypt *gkcrypt, uint64_t index)
{
	assert(index > 0);
	chiaki_gkcrypt_gen_gmac_key(index, gkcrypt->key_gmac_base, gkcrypt->iv, gkcrypt->key_gmac_current);
	gkcrypt->key_gmac_index_current = index;
}

CHIAKI_EXPORT void chiaki_gkcrypt_gen_tmp_gmac_key(ChiakiGKCrypt *gkcrypt, uint64_t index, uint8_t *key_out)
{
	if(index)
		chiaki_gkcrypt_gen_gmac_key(index, gkcrypt->key_gmac_base, gkcrypt->iv, key_out);
	else
		memcpy(key_out, gkcrypt->key_gmac_base, sizeof(gkcrypt->key_gmac_base));
}

static void gkcrypt_fill_counters(const ChiakiGKCrypt *gkcrypt, uint64_t key_pos, uint8_t *buf, size_t buf_size)
{
	uint64_t counter_offset = (key_pos / CHIAKI_GKCRYPT_BLOCK_SIZE);

	for(uint8_t *cur = buf, *end = buf + buf_size; cur < end; cur += CHIAKI_GKCRYPT_BLOCK_SIZE)
		counter_add(cur, gkcrypt->iv, counter_offset++);
}

static ChiakiErrorCode gkcrypt_encrypt_counters_ecb(ChiakiGKCrypt *gkcrypt, uint8_t *buf, size_t buf_size
#ifndef CHIAKI_LIB_ENABLE_MBEDTLS
	, EVP_CIPHER_CTX *reusable_ctx
#endif
)
{
#ifdef CHIAKI_LIB_ENABLE_MBEDTLS
	// build mbedtls aes context
	mbedtls_aes_context ctx;
	mbedtls_aes_init(&ctx);

	if(mbedtls_aes_setkey_enc(&ctx, gkcrypt->key_base, 128) != 0)
	{
		mbedtls_aes_free(&ctx);
		return CHIAKI_ERR_UNKNOWN;
	}

	for(size_t i = 0; i < buf_size; i += CHIAKI_GKCRYPT_BLOCK_SIZE)
	{
		// loop over all blocks of 16 bytes (128 bits)
		if(mbedtls_aes_crypt_ecb(&ctx, MBEDTLS_AES_ENCRYPT, buf + i, buf + i) != 0)
		{
			mbedtls_aes_free(&ctx);
			return CHIAKI_ERR_UNKNOWN;
		}
	}

	mbedtls_aes_free(&ctx);
	return CHIAKI_ERR_SUCCESS;
#else
	if(buf_size > (size_t)INT_MAX)
		return CHIAKI_ERR_INVALID_DATA;

	EVP_CIPHER_CTX *ctx = reusable_ctx;
	bool owns_ctx = false;
	if(!ctx)
	{
		ctx = gkcrypt_create_ecb_ctx(gkcrypt->key_base);
		if(!ctx)
			return CHIAKI_ERR_UNKNOWN;
		owns_ctx = true;
	}

	int outl = 0;
	int ok = EVP_EncryptUpdate(ctx, buf, &outl, buf, (int)buf_size);

	if(owns_ctx)
		EVP_CIPHER_CTX_free(ctx);

	if(!ok || (size_t)outl != buf_size)
		return CHIAKI_ERR_UNKNOWN;

	return CHIAKI_ERR_SUCCESS;
#endif
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_gkcrypt_gen_key_stream(ChiakiGKCrypt *gkcrypt, uint64_t key_pos, uint8_t *buf, size_t buf_size)
{
	assert(key_pos % CHIAKI_GKCRYPT_BLOCK_SIZE == 0);
	assert(buf_size % CHIAKI_GKCRYPT_BLOCK_SIZE == 0);

	if(!buf_size)
		return CHIAKI_ERR_SUCCESS;

	gkcrypt_fill_counters(gkcrypt, key_pos, buf, buf_size);

#ifndef CHIAKI_LIB_ENABLE_MBEDTLS
	if(gkcrypt->ctx_mutexes_init)
	{
		chiaki_mutex_lock(&gkcrypt->key_stream_ctx_mutex);
		ChiakiErrorCode err = gkcrypt_encrypt_counters_ecb(gkcrypt, buf, buf_size, gkcrypt->key_stream_ctx);
		chiaki_mutex_unlock(&gkcrypt->key_stream_ctx_mutex);
		return err;
	}
	return gkcrypt_encrypt_counters_ecb(gkcrypt, buf, buf_size, NULL);
#else
	return gkcrypt_encrypt_counters_ecb(gkcrypt, buf, buf_size);
#endif
}

static bool gkcrypt_key_buf_should_generate(ChiakiGKCrypt *gkcrypt)
{
	return gkcrypt->last_key_pos > gkcrypt->key_buf_key_pos_min + gkcrypt->key_buf_populated / 2;
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_gkcrypt_get_key_stream(ChiakiGKCrypt *gkcrypt, uint64_t key_pos, uint8_t *buf, size_t buf_size)
{
	if(!buf_size)
		return CHIAKI_ERR_SUCCESS;

	if(!gkcrypt->key_buf)
		return chiaki_gkcrypt_gen_key_stream(gkcrypt, key_pos, buf, buf_size);

	chiaki_mutex_lock(&gkcrypt->key_buf_mutex);

	if(key_pos + buf_size > gkcrypt->last_key_pos)
		gkcrypt->last_key_pos = key_pos + buf_size;
	bool signal = gkcrypt_key_buf_should_generate(gkcrypt);

	ChiakiErrorCode err;
	if(key_pos < gkcrypt->key_buf_key_pos_min
		|| key_pos + buf_size > gkcrypt->key_buf_key_pos_min + gkcrypt->key_buf_populated)
	{
		uint64_t key_buf_size = gkcrypt->key_buf_size;
		size_t key_buf_start_offset = gkcrypt->key_buf_start_offset;
		uint64_t key_buf_populated = gkcrypt->key_buf_populated;
		uint64_t key_buf_key_pos_min = gkcrypt->key_buf_key_pos_min;
		uint64_t last_key_pos = gkcrypt->last_key_pos;
		chiaki_mutex_unlock(&gkcrypt->key_buf_mutex);

		CHIAKI_LOGW(gkcrypt->log, "Requested key stream for key pos %#llx on GKCrypt %d, but it's not in the buffer:"
				" key buf size %#llx, start offset: %#llx, populated: %#llx, min key pos: %#llx, last key pos: %#llx",
				(unsigned long long)key_pos,
				gkcrypt->index,
				(unsigned long long)key_buf_size,
				(unsigned long long)key_buf_start_offset,
				(unsigned long long)key_buf_populated,
				(unsigned long long)key_buf_key_pos_min,
				(unsigned long long)last_key_pos);
		err = chiaki_gkcrypt_gen_key_stream(gkcrypt, key_pos, buf, buf_size);
	}
	else
	{
		size_t offset_in_buf = (size_t)((key_pos - gkcrypt->key_buf_key_pos_min + gkcrypt->key_buf_start_offset) % gkcrypt->key_buf_size);
		size_t end = offset_in_buf + buf_size;
		if(end > gkcrypt->key_buf_size)
		{
			size_t excess = (size_t)(end - gkcrypt->key_buf_size);
			memcpy(buf, gkcrypt->key_buf + offset_in_buf, buf_size - excess);
			memcpy(buf + (buf_size - excess), gkcrypt->key_buf, excess);
		}
		else
			memcpy(buf, gkcrypt->key_buf + offset_in_buf, buf_size);
		err = CHIAKI_ERR_SUCCESS;
		chiaki_mutex_unlock(&gkcrypt->key_buf_mutex);
	}

	if(signal)
		chiaki_cond_signal(&gkcrypt->key_buf_cond);

	return err;
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_gkcrypt_decrypt(ChiakiGKCrypt *gkcrypt, uint64_t key_pos, uint8_t *buf, size_t buf_size)
{
	if(!buf_size)
		return CHIAKI_ERR_SUCCESS;

	uint64_t padding_pre = key_pos % CHIAKI_GKCRYPT_BLOCK_SIZE;
	size_t full_size = ((padding_pre + buf_size + CHIAKI_GKCRYPT_BLOCK_SIZE - 1) / CHIAKI_GKCRYPT_BLOCK_SIZE) * CHIAKI_GKCRYPT_BLOCK_SIZE;

	uint8_t stack_buf[DECRYPT_STACK_BUF_SIZE];
	uint8_t *key_stream = full_size <= sizeof(stack_buf) ? stack_buf : malloc(full_size);
	if(!key_stream)
		return CHIAKI_ERR_MEMORY;

	ChiakiErrorCode err = chiaki_gkcrypt_get_key_stream(gkcrypt, key_pos - padding_pre, key_stream, full_size);
	if(err == CHIAKI_ERR_SUCCESS)
		xor_bytes(buf, key_stream + padding_pre, buf_size);

	if(key_stream != stack_buf)
		free(key_stream);

	return err;
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_gkcrypt_gmac(ChiakiGKCrypt *gkcrypt, uint64_t key_pos, const uint8_t *buf, size_t buf_size, uint8_t *gmac_out)
{
#ifndef CHIAKI_LIB_ENABLE_MBEDTLS
	if(buf_size > (size_t)INT_MAX)
		return CHIAKI_ERR_INVALID_DATA;

	bool locked = gkcrypt->ctx_mutexes_init;
	if(locked)
		chiaki_mutex_lock(&gkcrypt->gmac_ctx_mutex);
#endif

	uint8_t iv[CHIAKI_GKCRYPT_BLOCK_SIZE];
	counter_add(iv, gkcrypt->iv, key_pos / 0x10);

	uint8_t *gmac_key = gkcrypt->key_gmac_current;
	uint8_t gmac_key_tmp[CHIAKI_GKCRYPT_BLOCK_SIZE];
	uint64_t key_index = (key_pos > 0 ? key_pos - 1 : 0) / CHIAKI_GKCRYPT_GMAC_KEY_REFRESH_KEY_POS;

	if(key_index > gkcrypt->key_gmac_index_current)
	{
		chiaki_gkcrypt_gen_new_gmac_key(gkcrypt, key_index);
	}
	else if(key_index < gkcrypt->key_gmac_index_current)
	{
		chiaki_gkcrypt_gen_tmp_gmac_key(gkcrypt, key_index, gmac_key_tmp);
		gmac_key = gmac_key_tmp;
	}

#ifdef CHIAKI_LIB_ENABLE_MBEDTLS
	// build mbedtls gcm context AES_128_GCM
	// Encryption
	mbedtls_gcm_context actx;
	mbedtls_gcm_init(&actx);
	// set gmac_key 128 bits key
	if(mbedtls_gcm_setkey(&actx, MBEDTLS_CIPHER_ID_AES, gmac_key, CHIAKI_GKCRYPT_BLOCK_SIZE * 8) != 0)
	{
		mbedtls_gcm_free(&actx);
		return CHIAKI_ERR_UNKNOWN;
	}

	// encrypt without additional data
	if(mbedtls_gcm_starts(&actx, MBEDTLS_GCM_ENCRYPT, iv, CHIAKI_GKCRYPT_BLOCK_SIZE, NULL, 0) != 0)
	{
		mbedtls_gcm_free(&actx);
		return CHIAKI_ERR_UNKNOWN;
	}
	// set "additional data" only whitout input nor output
	// to get the same result as:
	// EVP_EncryptUpdate(ctx, NULL, &len, buf, (int)buf_size)
	if(mbedtls_gcm_crypt_and_tag(&actx, MBEDTLS_GCM_ENCRYPT,
		   0, iv, CHIAKI_GKCRYPT_BLOCK_SIZE,
		   buf, buf_size, NULL, NULL,
		   CHIAKI_GKCRYPT_GMAC_SIZE, gmac_out) != 0)
	{

		mbedtls_gcm_free(&actx);
		return CHIAKI_ERR_UNKNOWN;
	}

	mbedtls_gcm_free(&actx);

	return CHIAKI_ERR_SUCCESS;
#else
	ChiakiErrorCode ret = CHIAKI_ERR_SUCCESS;

	EVP_CIPHER_CTX *ctx = gkcrypt->gmac_ctx;
	bool owns_ctx = false;
	const uint8_t *key_to_set = gmac_key;

	if(!ctx)
	{
		ctx = gkcrypt_create_gmac_ctx();
		if(!ctx)
		{
			ret = CHIAKI_ERR_MEMORY;
			goto fail;
		}
		owns_ctx = true;
	}
	else if(gkcrypt->gmac_ctx_key_set && memcmp(gkcrypt->gmac_ctx_key, gmac_key, CHIAKI_GKCRYPT_BLOCK_SIZE) == 0)
	{
		key_to_set = NULL;
	}

	if(!EVP_CipherInit_ex(ctx, NULL, NULL, key_to_set, iv, 1))
	{
		ret = CHIAKI_ERR_UNKNOWN;
		goto fail_cipher;
	}

	if(!owns_ctx && key_to_set)
	{
		memcpy(gkcrypt->gmac_ctx_key, gmac_key, CHIAKI_GKCRYPT_BLOCK_SIZE);
		gkcrypt->gmac_ctx_key_set = true;
	}

	int len;
	if(!EVP_EncryptUpdate(ctx, NULL, &len, buf, (int)buf_size))
	{
		ret = CHIAKI_ERR_UNKNOWN;
		goto fail_cipher;
	}

	if(!EVP_EncryptFinal_ex(ctx, NULL, &len))
	{
		ret = CHIAKI_ERR_UNKNOWN;
		goto fail_cipher;
	}

	if(!EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, CHIAKI_GKCRYPT_GMAC_SIZE, gmac_out))
	{
		ret = CHIAKI_ERR_UNKNOWN;
		goto fail_cipher;
	}

fail_cipher:
	if(owns_ctx)
		EVP_CIPHER_CTX_free(ctx);
	else if(ret != CHIAKI_ERR_SUCCESS)
	{
		gkcrypt->gmac_ctx_key_set = false;
		if(!EVP_CIPHER_CTX_reset(ctx)
			|| !EVP_CipherInit_ex(ctx, EVP_aes_128_gcm(), NULL, NULL, NULL, 1)
			|| !EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, CHIAKI_GKCRYPT_BLOCK_SIZE, NULL))
		{
			EVP_CIPHER_CTX_free(ctx);
			gkcrypt->gmac_ctx = NULL;
		}
	}
fail:
	if(locked)
		chiaki_mutex_unlock(&gkcrypt->gmac_ctx_mutex);
	return ret;
#endif
}

static bool key_buf_mutex_pred(void *user)
{
	ChiakiGKCrypt *gkcrypt = user;
	if(gkcrypt->key_buf_thread_stop)
		return true;

	if(gkcrypt->key_buf_populated < gkcrypt->key_buf_size)
		return true;

	if(gkcrypt_key_buf_should_generate(gkcrypt))
		return true;

	return false;
}

static size_t gkcrypt_max_evict_size(const ChiakiGKCrypt *gkcrypt)
{
	size_t quarter = (size_t)((gkcrypt->key_buf_size / 4) / KEY_BUF_CHUNK_SIZE) * KEY_BUF_CHUNK_SIZE;
	if(quarter < KEY_BUF_CHUNK_SIZE)
		quarter = KEY_BUF_CHUNK_SIZE;
	if(quarter > KEY_BUF_BATCH_MAX_SIZE)
		quarter = KEY_BUF_BATCH_MAX_SIZE;
	return quarter;
}

static ChiakiErrorCode gkcrypt_generate_next_chunk(ChiakiGKCrypt *gkcrypt)
{
	assert(gkcrypt->key_buf_populated + KEY_BUF_CHUNK_SIZE <= gkcrypt->key_buf_size);
	size_t buf_offset = (size_t)((gkcrypt->key_buf_start_offset + gkcrypt->key_buf_populated) % gkcrypt->key_buf_size);
	size_t free_space = (size_t)(gkcrypt->key_buf_size - gkcrypt->key_buf_populated);
	size_t contig = (size_t)(gkcrypt->key_buf_size - buf_offset);
	size_t gen_size = KEY_BUF_BATCH_MAX_SIZE;
	if(gen_size > free_space)
		gen_size = free_space;
	if(gen_size > contig)
		gen_size = contig;

	uint64_t key_pos = gkcrypt->key_buf_key_pos_min + gkcrypt->key_buf_populated;
	uint8_t *buf_start = gkcrypt->key_buf + buf_offset;

	chiaki_mutex_unlock(&gkcrypt->key_buf_mutex);

	gkcrypt_fill_counters(gkcrypt, key_pos, buf_start, gen_size);
#ifndef CHIAKI_LIB_ENABLE_MBEDTLS
	ChiakiErrorCode err = gkcrypt_encrypt_counters_ecb(gkcrypt, buf_start, gen_size, gkcrypt->key_stream_thread_ctx);
#else
	ChiakiErrorCode err = gkcrypt_encrypt_counters_ecb(gkcrypt, buf_start, gen_size);
#endif
	if(err != CHIAKI_ERR_SUCCESS)
		CHIAKI_LOGE(gkcrypt->log, "GKCrypt failed to generate key stream chunk");

	chiaki_mutex_lock(&gkcrypt->key_buf_mutex);

	if(err == CHIAKI_ERR_SUCCESS)
		gkcrypt->key_buf_populated += gen_size;

	return err;
}

static void *gkcrypt_thread_func(void *user)
{
	ChiakiGKCrypt *gkcrypt = user;
	chiaki_thread_set_affinity(CHIAKI_THREAD_NAME_GKCRYPT);
	CHIAKI_LOGV(gkcrypt->log, "GKCrypt %d thread starting", (int)gkcrypt->index);

	ChiakiErrorCode err = chiaki_mutex_lock(&gkcrypt->key_buf_mutex);
	assert(err == CHIAKI_ERR_SUCCESS);
	while(1)
	{
		err = chiaki_cond_wait_pred(&gkcrypt->key_buf_cond, &gkcrypt->key_buf_mutex, key_buf_mutex_pred, gkcrypt);

		if(gkcrypt->key_buf_thread_stop || err != CHIAKI_ERR_SUCCESS)
			break;

		/*
		CHIAKI_LOGV(gkcrypt->log, "GKCrypt %d key buf size %#llx, start offset: %#llx, populated: %#llx, min key pos: %#llx, last key pos: %#llx, generating next chunk",
					(int)gkcrypt->index,
					(unsigned long long)gkcrypt->key_buf_size,
					(unsigned long long)gkcrypt->key_buf_start_offset,
					(unsigned long long)gkcrypt->key_buf_populated,
					(unsigned long long)gkcrypt->key_buf_key_pos_min,
					(unsigned long long)gkcrypt->last_key_pos);
		*/

		if(gkcrypt->last_key_pos > gkcrypt->key_buf_key_pos_min + gkcrypt->key_buf_populated)
		{
			// skip ahead if the last key pos is already beyond our buffer
			uint64_t key_pos = (gkcrypt->last_key_pos / KEY_BUF_CHUNK_SIZE) * KEY_BUF_CHUNK_SIZE;
			if(key_pos > gkcrypt->key_buf_key_pos_min)
			{
				CHIAKI_LOGW(gkcrypt->log, "Already requested a higher key pos than in the buffer, skipping ahead from min %#llx to %#llx",
							(unsigned long long)gkcrypt->key_buf_key_pos_min,
							(unsigned long long)key_pos);
				gkcrypt->key_buf_key_pos_min = key_pos;
				gkcrypt->key_buf_start_offset = 0;
				gkcrypt->key_buf_populated = 0;
			}
		}
		else if(gkcrypt->key_buf_populated == gkcrypt->key_buf_size)
		{
			size_t evict_size = gkcrypt_max_evict_size(gkcrypt);
			size_t contig = (size_t)(gkcrypt->key_buf_size - gkcrypt->key_buf_start_offset);
			if(evict_size > contig)
				evict_size = contig;

			gkcrypt->key_buf_start_offset = (size_t)((gkcrypt->key_buf_start_offset + evict_size) % gkcrypt->key_buf_size);
			gkcrypt->key_buf_key_pos_min += evict_size;
			gkcrypt->key_buf_populated -= evict_size;
		}
		err = gkcrypt_generate_next_chunk(gkcrypt);
		if(err != CHIAKI_ERR_SUCCESS)
			break;
	}

	chiaki_mutex_unlock(&gkcrypt->key_buf_mutex);
	return NULL;
}

CHIAKI_EXPORT void chiaki_key_state_init(ChiakiKeyState *state)
{
	state->prev = 0;
}

CHIAKI_EXPORT uint64_t chiaki_key_state_request_pos(ChiakiKeyState *state, uint32_t low, bool commit)
{
	uint32_t prev_low = (uint32_t)state->prev;
	uint32_t high = (uint32_t)(state->prev >> 32);
	if(chiaki_seq_num_32_gt(low, prev_low) && low < prev_low)
		high++;
	else if(chiaki_seq_num_32_lt(low, prev_low) && low > prev_low && high)
		high--;
	uint64_t res = (((uint64_t)high) << 32) | ((uint64_t)low);
	if(commit)
		state->prev = res;
	return res;
}

CHIAKI_EXPORT void chiaki_key_state_commit(ChiakiKeyState *state, uint64_t prev)
{
	state->prev = prev;
}
