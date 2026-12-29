// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "lightmeter.h"

#include <libplacebo/log.h>
#include <libplacebo/renderer.h>
#include <libplacebo/vulkan.h>

#include <QTest>

#include <cmath>
#include <vector>

namespace
{
	constexpr int width = 640;
	constexpr int height = 360;

	float PqOf(float nits)
	{
		const float p = std::pow(nits / 10000.0f, 2610.0f / 16384.0f);
		return std::pow((0.8359375f + 18.8515625f * p) / (1.0f + 18.6875f * p), 2523.0f / 32.0f);
	}

	void Log(void *, pl_log_level, const char *message) { qWarning("%s", message); }
}

// Renders pictures of known brightness on the real GPU, without a window
class LightMeterTest : public QObject
{
	Q_OBJECT

	pl_log log = nullptr;
	pl_vulkan vulkan = nullptr;
	pl_gpu gpu = nullptr;
	pl_renderer renderer = nullptr;
	pl_tex source = nullptr;
	pl_tex target = nullptr;

	// The left half in one grey and the right half in another, as encoded values
	void Fill(float left, float right)
	{
		std::vector<float> pixels(width * height * 4);
		for(int i = 0; i < width * height; i++)
		{
			const float value = i % width < width / 2 ? left : right;
			pixels[i * 4] = pixels[i * 4 + 1] = pixels[i * 4 + 2] = value;
			pixels[i * 4 + 3] = 1;
		}
		pl_tex_transfer_params upload = {};
		upload.tex = source;
		upload.ptr = pixels.data();
		QVERIFY(pl_tex_upload(gpu, &upload));
	}

	std::vector<float> Render(const pl_hook *hook, const pl_color_space &color)
	{
		pl_frame image = {};
		image.num_planes = 1;
		image.planes[0].texture = source;
		image.planes[0].components = 4;
		for(int i = 0; i < 4; i++)
			image.planes[0].component_mapping[i] = i;
		image.repr = pl_color_repr_rgb;
		image.color = color;
		pl_frame output = image;
		output.planes[0].texture = target;
		pl_render_params params = pl_render_fast_params;
		params.hooks = &hook;
		params.num_hooks = hook ? 1 : 0;
		if(!pl_render_image(renderer, &image, &output, &params) || pl_renderer_get_errors(renderer).errors)
			return {};
		std::vector<float> pixels(width * height * 4);
		pl_tex_transfer_params download = {};
		download.tex = target;
		download.ptr = pixels.data();
		return pl_tex_download(gpu, &download) ? pixels : std::vector<float>();
	}

	private slots:
		void initTestCase()
		{
			pl_log_params log_params = {};
			log_params.log_cb = Log;
			log_params.log_level = PL_LOG_ERR;
			log = pl_log_create(PL_API_VER, &log_params);
			pl_vulkan_params params = pl_vulkan_default_params;
			params.allow_software = true;
			vulkan = pl_vulkan_create(log, &params);
			if(!vulkan)
				QSKIP("No Vulkan device here");
			gpu = vulkan->gpu;
			const pl_fmt format = pl_find_fmt(gpu, PL_FMT_FLOAT, 4, 32, 32,
				static_cast<pl_fmt_caps>(PL_FMT_CAP_SAMPLEABLE | PL_FMT_CAP_RENDERABLE | PL_FMT_CAP_HOST_READABLE));
			if(!format)
				QSKIP("No floating point textures here");
			pl_tex_params tex = {};
			tex.w = width;
			tex.h = height;
			tex.format = format;
			tex.sampleable = true;
			tex.renderable = true;
			tex.host_writable = true;
			tex.host_readable = true;
			source = pl_tex_create(gpu, &tex);
			target = pl_tex_create(gpu, &tex);
			renderer = pl_renderer_create(log, gpu);
			QVERIFY(source && target && renderer);
		}

		void cleanupTestCase()
		{
			if(gpu)
			{
				pl_tex_destroy(gpu, &source);
				pl_tex_destroy(gpu, &target);
			}
			pl_renderer_destroy(&renderer);
			pl_vulkan_destroy(&vulkan);
			pl_log_destroy(&log);
		}

		void MeasuresNits_data()
		{
			QTest::addColumn<bool>("hdr");
			QTest::addColumn<float>("left");
			QTest::addColumn<float>("right");
			QTest::addColumn<float>("left_nits");
			QTest::addColumn<float>("right_nits");
			QTest::addColumn<double>("above");
			QTest::newRow("hdr") << true << PqOf(1000) << PqOf(100) << 1000.0f << 100.0f << 50.0;
			QTest::newRow("sdr white is not a highlight") << true << PqOf(203) << PqOf(0) << 203.0f << 0.0f << 0.0;
			QTest::newRow("sdr") << false << 1.0f << 0.0f << 100.0f << 0.0f << 0.0;
		}

		void MeasuresNits()
		{
			QFETCH(bool, hdr);
			QFETCH(float, left);
			QFETCH(float, right);
			QFETCH(float, left_nits);
			QFETCH(float, right_nits);
			QFETCH(double, above);
			if(!gpu->glsl.compute)
				QSKIP("No compute shaders here");
			LightMeter meter;
			Fill(left, right);
			const pl_color_space color = hdr ? pl_color_space_hdr10 : pl_color_space_bt709;
			QVERIFY(!Render(meter.Hook(gpu, {.measure = true, .marker_x = 0.25f}), color).empty());
			pl_gpu_finish(gpu);
			QVERIFY(!Render(meter.Hook(gpu, {.measure = true, .marker_x = 0.75f}), color).empty());

			const LightLevels first = meter.Levels();
			QCOMPARE(first.measurements, uint64_t(1));
			QCOMPARE(first.hdr, hdr);
			const auto near = [](double value, double expected) { return std::abs(value - expected) <= 0.5 + expected * 0.01; };
			QVERIFY2(near(first.peak, left_nits), qPrintable(QString::number(first.peak)));
			QVERIFY2(near(first.average, (left_nits + right_nits) / 2), qPrintable(QString::number(first.average)));
			QVERIFY2(near(first.above_percent, above), qPrintable(QString::number(first.above_percent)));
			QVERIFY2(near(first.marker, left_nits), qPrintable(QString::number(first.marker)));
			QVERIFY2(near(first.most_above_percent, above), qPrintable(QString::number(first.most_above_percent)));
			// Half of each picture but the one with the highlight is at SDR white
			QVERIFY2(near(first.most_near_white_percent, above > 0 ? 0 : 50), qPrintable(QString::number(first.most_near_white_percent)));

			// The highest values stay when the picture turns dark
			pl_gpu_finish(gpu);
			Fill(0, 0);
			QVERIFY(!Render(meter.Hook(gpu, {.measure = true}), color).empty());
			QVERIFY(near(meter.Levels().marker, right_nits));
			pl_gpu_finish(gpu);
			meter.Hook(gpu, {});
			QVERIFY(near(meter.Levels().peak, 0));
			QVERIFY(near(meter.Levels().max_cll, left_nits));
			meter.Destroy(gpu);
		}

		void SdrBrightnessTakesTimeAndAnHdrStream()
		{
			LightLevels levels;
			levels.hdr = true;
			levels.seconds = 19;
			levels.most_near_white_percent = 5;
			QVERIFY(!levels.SdrBrightness());
			levels.seconds = 20;
			QVERIFY(levels.SdrBrightness());
			levels.most_above_percent = 0.05;
			QVERIFY(!levels.SdrBrightness());
			levels.most_above_percent = 0;
			// A dark scene proves nothing
			levels.most_near_white_percent = 0.5;
			QVERIFY(!levels.SdrBrightness());
			levels.most_near_white_percent = 5;
			levels.hdr = false;
			QVERIFY(!levels.SdrBrightness());
		}

		void ResettingForgetsWhatIsStillBeingMeasured()
		{
			if(!gpu->glsl.compute)
				QSKIP("No compute shaders here");
			LightMeter meter;
			Fill(PqOf(1000), PqOf(1000));
			QVERIFY(!Render(meter.Hook(gpu, {.measure = true}), pl_color_space_hdr10).empty());
			meter.Reset();
			pl_gpu_finish(gpu);
			meter.Hook(gpu, {.measure = true});
			QCOMPARE(meter.Levels().measurements, uint64_t(0));
			QCOMPARE(meter.Levels().max_cll, 0.0);
			meter.Destroy(gpu);
		}

		void ContentPeakRisesOnlyForWhatLasts()
		{
			using namespace std::chrono_literals;
			ContentPeak peak;
			QCOMPARE(peak.Nits(), ContentPeak::assumed_nits);
			std::chrono::steady_clock::time_point now{1s};
			const auto run = [&](double nits, std::chrono::milliseconds length) {
				for(const auto end = now + length; now < end; now += 16ms)
					peak.Note(nits, now);
			};
			// One bright moment among dim frames
			run(400, 1s);
			run(4000, 300ms);
			run(400, 3s);
			QCOMPARE(peak.Nits(), ContentPeak::assumed_nits);
			QVERIFY(!peak.Measured());
			// Something that lasts
			run(1600, 3s);
			QCOMPARE(peak.Nits(), 1600.0);
			QVERIFY(peak.Measured());
			// It never falls while the stream lasts
			run(300, 5s);
			QCOMPARE(peak.Nits(), 1600.0);
			peak.Reset();
			QCOMPARE(peak.Nits(), ContentPeak::assumed_nits);
		}

		void MeasuringLeavesThePictureAlone()
		{
			LightMeter meter;
			Fill(PqOf(1000), PqOf(100));
			const auto plain = Render(nullptr, pl_color_space_hdr10);
			const auto measured = Render(meter.Hook(gpu, {.measure = true}), pl_color_space_hdr10);
			QVERIFY(!plain.empty());
			QCOMPARE(measured.size(), plain.size());
			for(size_t i = 0; i < plain.size(); i += 997)
				QVERIFY(std::abs(plain[i] - measured[i]) < 0.005f);
			meter.Destroy(gpu);
		}

		void DrawsBrightnessAsColours()
		{
			LightMeter meter;
			Fill(PqOf(1000), PqOf(100));
			const size_t left = (height / 4 * width + width / 4) * 4;
			const size_t right = (height / 4 * width + width * 3 / 4) * 4;

			auto shown = Render(meter.Hook(gpu, {.analysis = PictureAnalysis::Heatmap}), pl_color_space_hdr10);
			QVERIFY(!shown.empty());
			// 1000 nits is red and 100 nits is cyan, here in BT.2020 with 1 at 203 nits
			const float red[] = {0.6439f, 0.1151f, 0.0208f};
			const float cyan[] = {0.3232f, 0.7930f, 0.9704f};
			for(int i = 0; i < 3; i++)
			{
				QVERIFY2(std::abs(shown[left + i] - PqOf(red[i] * 203)) < 0.02f, qPrintable(QString::number(shown[left + i])));
				QVERIFY2(std::abs(shown[right + i] - PqOf(cyan[i] * 203)) < 0.02f, qPrintable(QString::number(shown[right + i])));
			}

			shown = Render(meter.Hook(gpu, {.analysis = PictureAnalysis::Highlights}), pl_color_space_hdr10);
			QVERIFY(!shown.empty());
			// Near 1000 nits is magenta, and the rest stays grey
			QVERIFY(shown[left] > shown[left + 1] + 0.1f);
			QVERIFY(std::abs(shown[right] - shown[right + 1]) < 0.02f);
			meter.Destroy(gpu);
		}
};

QTEST_GUILESS_MAIN(LightMeterTest)

#include "lightmeter_test.moc"
