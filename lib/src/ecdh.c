// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <chiaki/session.h>
#include <chiaki/ecdh.h>
#include <chiaki/base64.h>

#ifdef CHIAKI_LIB_ENABLE_MBEDTLS
#include "mbedtls/entropy.h"
#include "mbedtls/md.h"
#else
#include <openssl/evp.h>
#include <openssl/ec.h>
#include <openssl/hmac.h>
#include <openssl/bn.h>
#include <openssl/obj_mac.h>
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
#define CHIAKI_OPENSSL_3
#include <openssl/core_names.h>
#include <openssl/param_build.h>
#endif
#endif

// memset
#include <string.h>

#include <stdio.h>

#ifndef CHIAKI_LIB_ENABLE_MBEDTLS
/**
 * Create a secp256k1 EVP_PKEY from a raw uncompressed/compressed public point
 * and optionally a raw big-endian private scalar (private_key may be NULL).
 */
static EVP_PKEY *ec_pkey_from_raw(const uint8_t *private_key, size_t private_key_size, const uint8_t *public_key, size_t public_key_size)
{
	EVP_PKEY *pkey = NULL;
#ifdef CHIAKI_OPENSSL_3
	OSSL_PARAM_BLD *bld = NULL;
	OSSL_PARAM *params = NULL;
	BIGNUM *priv_bn = NULL;
	EVP_PKEY_CTX *ctx = NULL;

	bld = OSSL_PARAM_BLD_new();
	if(!bld)
		goto beach;
	if(!OSSL_PARAM_BLD_push_utf8_string(bld, OSSL_PKEY_PARAM_GROUP_NAME, SN_secp256k1, 0))
		goto beach;
	if(!OSSL_PARAM_BLD_push_octet_string(bld, OSSL_PKEY_PARAM_PUB_KEY, public_key, public_key_size))
		goto beach;
	if(private_key)
	{
		priv_bn = BN_bin2bn(private_key, (int)private_key_size, NULL);
		if(!priv_bn || !OSSL_PARAM_BLD_push_BN(bld, OSSL_PKEY_PARAM_PRIV_KEY, priv_bn))
			goto beach;
	}
	params = OSSL_PARAM_BLD_to_param(bld);
	if(!params)
		goto beach;

	ctx = EVP_PKEY_CTX_new_from_name(NULL, "EC", NULL);
	if(!ctx || EVP_PKEY_fromdata_init(ctx) <= 0)
		goto beach;
	if(EVP_PKEY_fromdata(ctx, &pkey, private_key ? EVP_PKEY_KEYPAIR : EVP_PKEY_PUBLIC_KEY, params) <= 0)
		pkey = NULL;

beach:
	EVP_PKEY_CTX_free(ctx);
	OSSL_PARAM_free(params);
	BN_clear_free(priv_bn);
	OSSL_PARAM_BLD_free(bld);
	return pkey;
#else
	EC_KEY *key = EC_KEY_new_by_curve_name(NID_secp256k1);
	BIGNUM *priv_bn = NULL;
	EC_POINT *pub_point = NULL;
	if(!key)
		return NULL;
	const EC_GROUP *group = EC_KEY_get0_group(key);

	pub_point = EC_POINT_new(group);
	if(!pub_point || !EC_POINT_oct2point(group, pub_point, public_key, public_key_size, NULL))
		goto beach;
	if(!EC_KEY_set_public_key(key, pub_point))
		goto beach;
	if(private_key)
	{
		priv_bn = BN_bin2bn(private_key, (int)private_key_size, NULL);
		if(!priv_bn || !EC_KEY_set_private_key(key, priv_bn))
			goto beach;
	}

	pkey = EVP_PKEY_new();
	if(pkey && !EVP_PKEY_set1_EC_KEY(pkey, key))
	{
		EVP_PKEY_free(pkey);
		pkey = NULL;
	}

beach:
	BN_clear_free(priv_bn);
	EC_POINT_free(pub_point);
	EC_KEY_free(key);
	return pkey;
#endif
}
#endif

CHIAKI_EXPORT ChiakiErrorCode chiaki_ecdh_init(ChiakiECDH *ecdh)
{
	memset(ecdh, 0, sizeof(ChiakiECDH));
#ifdef CHIAKI_LIB_ENABLE_MBEDTLS
#define CHECK(err) if((err) != 0) { \
	chiaki_ecdh_fini(ecdh); \
	return CHIAKI_ERR_UNKNOWN; }
	// mbedtls ecdh example:
	// https://github.com/ARMmbed/mbedtls/blob/development/programs/pkey/ecdh_curve25519.c
	const char pers[] = "ecdh";
	mbedtls_entropy_context entropy;
	//init RNG Seed context
	mbedtls_entropy_init(&entropy);
	// init local key
	//mbedtls_ecp_keypair_init(&ecdh->key_local);
	mbedtls_ecdh_init(&ecdh->ctx);
	// init ecdh group
	// keep rng context in ecdh for later reuse
	mbedtls_ctr_drbg_init(&ecdh->drbg);

	// build RNG seed
	CHECK(mbedtls_ctr_drbg_seed(&ecdh->drbg, mbedtls_entropy_func, &entropy,
		(const unsigned char *) pers, sizeof pers));

	// build MBEDTLS_ECP_DP_SECP256K1 group
	CHECK(mbedtls_ecp_group_load(&ecdh->ctx.grp, MBEDTLS_ECP_DP_SECP256K1));
	// build key
	CHECK(mbedtls_ecdh_gen_public(&ecdh->ctx.grp, &ecdh->ctx.d,
		&ecdh->ctx.Q, mbedtls_ctr_drbg_random, &ecdh->drbg));

	// relese entropy ptr
	mbedtls_entropy_free(&entropy);
#undef CHECK

#else
	EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new_id(EVP_PKEY_EC, NULL);
	if(!ctx)
		return CHIAKI_ERR_UNKNOWN;
	if(EVP_PKEY_keygen_init(ctx) <= 0
		|| EVP_PKEY_CTX_set_ec_paramgen_curve_nid(ctx, NID_secp256k1) <= 0
		|| EVP_PKEY_keygen(ctx, &ecdh->key_local) <= 0)
	{
		EVP_PKEY_CTX_free(ctx);
		chiaki_ecdh_fini(ecdh);
		return CHIAKI_ERR_UNKNOWN;
	}
	EVP_PKEY_CTX_free(ctx);
#endif

	return CHIAKI_ERR_SUCCESS;
}

CHIAKI_EXPORT void chiaki_ecdh_fini(ChiakiECDH *ecdh)
{
#ifdef CHIAKI_LIB_ENABLE_MBEDTLS
	mbedtls_ecdh_free(&ecdh->ctx);
	mbedtls_ctr_drbg_free(&ecdh->drbg);
#else
	EVP_PKEY_free(ecdh->key_local);
	ecdh->key_local = NULL;
#endif
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_ecdh_set_local_key(ChiakiECDH *ecdh, const uint8_t *private_key, size_t private_key_size, const uint8_t *public_key, size_t public_key_size)
{
#ifdef CHIAKI_LIB_ENABLE_MBEDTLS
	//https://tls.mbed.org/discussions/generic/publickey-binary-data-in-der
	// Load keys from buffers (i.e: config file)
	// TODO test

	// public
	int r = 0;
	r = mbedtls_ecp_point_read_binary(&ecdh->ctx.grp, &ecdh->ctx.Q, public_key, public_key_size);
	if(r != 0)
		return CHIAKI_ERR_UNKNOWN;

	// secret
	r = mbedtls_mpi_read_binary(&ecdh->ctx.d, private_key, private_key_size);
	if(r != 0)
		return CHIAKI_ERR_UNKNOWN;

	// regen key
	r = mbedtls_ecdh_gen_public(&ecdh->ctx.grp, &ecdh->ctx.d, &ecdh->ctx.Q, mbedtls_ctr_drbg_random, &ecdh->drbg);
	if(r != 0)
		return CHIAKI_ERR_UNKNOWN;

	return CHIAKI_ERR_SUCCESS;
#else
	EVP_PKEY *pkey = ec_pkey_from_raw(private_key, private_key_size, public_key, public_key_size);
	if(!pkey)
		return CHIAKI_ERR_UNKNOWN;
	EVP_PKEY_free(ecdh->key_local);
	ecdh->key_local = pkey;
	return CHIAKI_ERR_SUCCESS;
#endif
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_ecdh_get_local_pub_key(ChiakiECDH *ecdh, uint8_t *key_out, size_t *key_out_size, const uint8_t *handshake_key, uint8_t *sig_out, size_t *sig_out_size)
{
#ifdef CHIAKI_LIB_ENABLE_MBEDTLS
	mbedtls_md_context_t ctx;
	mbedtls_md_init(&ctx);

#define GOTO_ERROR(err) do { \
	if((err) !=0){ \
		goto error; \
	}} while(0)
	// extract pub key to build dh shared secret
	// this key is sent to the remote server
	GOTO_ERROR(mbedtls_ecp_point_write_binary( &ecdh->ctx.grp, &ecdh->ctx.Q,
		MBEDTLS_ECP_PF_UNCOMPRESSED, key_out_size, key_out, *key_out_size ));

	// https://tls.mbed.org/module-level-design-hashing
	// HMAC
	GOTO_ERROR(mbedtls_md_setup(&ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256) , 1));
	GOTO_ERROR(mbedtls_md_hmac_starts(&ctx, handshake_key, CHIAKI_HANDSHAKE_KEY_SIZE));
	GOTO_ERROR(mbedtls_md_hmac_update(&ctx, key_out, *key_out_size));
	GOTO_ERROR(mbedtls_md_hmac_finish(&ctx, sig_out));
	// SHA256 = 8*32
	*sig_out_size = 32;
#undef GOTO_ERROR
	mbedtls_md_free(&ctx);
	return CHIAKI_ERR_SUCCESS;

error:
	mbedtls_md_free(&ctx);
	return CHIAKI_ERR_UNKNOWN;
#else
#ifdef CHIAKI_OPENSSL_3
	if(!EVP_PKEY_set_utf8_string_param(ecdh->key_local, OSSL_PKEY_PARAM_EC_POINT_CONVERSION_FORMAT, OSSL_PKEY_EC_POINT_CONVERSION_FORMAT_UNCOMPRESSED))
		return CHIAKI_ERR_UNKNOWN;
	size_t pub_size = 0;
	if(!EVP_PKEY_get_octet_string_param(ecdh->key_local, OSSL_PKEY_PARAM_PUB_KEY, key_out, *key_out_size, &pub_size))
		return CHIAKI_ERR_UNKNOWN;
	*key_out_size = pub_size;
#else
	const EC_KEY *key = EVP_PKEY_get0_EC_KEY(ecdh->key_local);
	const EC_POINT *point = key ? EC_KEY_get0_public_key(key) : NULL;
	if(!point)
		return CHIAKI_ERR_UNKNOWN;

	*key_out_size = EC_POINT_point2oct(EC_KEY_get0_group(key), point, POINT_CONVERSION_UNCOMPRESSED, key_out, *key_out_size, NULL);
#endif
	if(!(*key_out_size))
		return CHIAKI_ERR_UNKNOWN;

	if(!HMAC(EVP_sha256(), handshake_key, CHIAKI_HANDSHAKE_KEY_SIZE, key_out, *key_out_size, sig_out, (unsigned int *)sig_out_size))
		return CHIAKI_ERR_UNKNOWN;
	return CHIAKI_ERR_SUCCESS;

#endif
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_ecdh_derive_secret(ChiakiECDH *ecdh, uint8_t *secret_out, const uint8_t *remote_key, size_t remote_key_size, const uint8_t *handshake_key, const uint8_t *remote_sig, size_t remote_sig_size)
{
	//compute DH shared key
#ifdef CHIAKI_LIB_ENABLE_MBEDTLS
	// https://github.com/ARMmbed/mbedtls/blob/development/programs/pkey/ecdh_curve25519.c#L151
#define GOTO_ERROR(err) do { \
	if((err) !=0){ \
		goto error;} \
	} while(0)

	GOTO_ERROR(mbedtls_mpi_lset(&ecdh->ctx.Qp.Z, 1));
	// load Qp point form remote PK
	GOTO_ERROR(mbedtls_ecp_point_read_binary(&ecdh->ctx.grp,
		&ecdh->ctx.Qp, remote_key, remote_key_size));

	// build shared secret (diffie-hellman)
	GOTO_ERROR(mbedtls_ecdh_compute_shared(&ecdh->ctx.grp,
		&ecdh->ctx.z, &ecdh->ctx.Qp, &ecdh->ctx.d,
		mbedtls_ctr_drbg_random, &ecdh->drbg));

	// export shared secret to data buffer
	GOTO_ERROR(mbedtls_mpi_write_binary(&ecdh->ctx.z,
		secret_out, CHIAKI_ECDH_SECRET_SIZE));

	return CHIAKI_ERR_SUCCESS;
error:
	return CHIAKI_ERR_UNKNOWN;

#else
	EVP_PKEY *remote_public_key = ec_pkey_from_raw(NULL, 0, remote_key, remote_key_size);
	if(!remote_public_key)
		return CHIAKI_ERR_UNKNOWN;

	ChiakiErrorCode err = CHIAKI_ERR_UNKNOWN;
	EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new(ecdh->key_local, NULL);
	size_t secret_size = CHIAKI_ECDH_SECRET_SIZE;
	if(ctx
		&& EVP_PKEY_derive_init(ctx) > 0
		&& EVP_PKEY_derive_set_peer(ctx, remote_public_key) > 0
		&& EVP_PKEY_derive(ctx, secret_out, &secret_size) > 0
		&& secret_size == CHIAKI_ECDH_SECRET_SIZE)
		err = CHIAKI_ERR_SUCCESS;

	EVP_PKEY_CTX_free(ctx);
	EVP_PKEY_free(remote_public_key);
	return err;
#endif
}
