/*
 * VDD meter: SAADC, input = internal VDD, gain 1/6, internal 0.6 V reference
 * (full scale 3.6 V), 12-bit, 16x oversampling, 10 us acquisition.
 * Prints 200 samples' mean / sd / min / max in mV, repeated every second.
 * SAADC gain/reference tolerance (nRF52840 PS) is about +/-1.5 % uncalibrated;
 * the SAADC is offset-calibrated at start.
 */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/sys/printk.h>
#include <zephyr/dt-bindings/adc/nrf-saadc.h>
#include <math.h>

static const struct device *adc = DEVICE_DT_GET(DT_NODELABEL(adc));

int main(void)
{
	struct adc_channel_cfg ch = {
		.gain = ADC_GAIN_1_6,
		.reference = ADC_REF_INTERNAL,
		.acquisition_time = ADC_ACQ_TIME(ADC_ACQ_TIME_MICROSECONDS, 10),
		.channel_id = 0,
		.input_positive = NRF_SAADC_VDD,
	};
	int16_t raw;
	struct adc_sequence seq = {
		.channels = BIT(0),
		.buffer = &raw,
		.buffer_size = sizeof(raw),
		.resolution = 12,
		.oversampling = 4, /* 2^4 = 16 */
		.calibrate = true,
	};

	if (!device_is_ready(adc) || adc_channel_setup(adc, &ch)) {
		printk("VDD ERROR adc setup\n");
		return 0;
	}
	for (int rep = 0;; rep++) {
		double s = 0, s2 = 0, mn = 1e9, mx = 0;
		const int n = 200;

		for (int i = 0; i < n; i++) {
			adc_read(adc, &seq);
			seq.calibrate = false;
			double mv = raw * 3600.0 / 4096.0;

			s += mv;
			s2 += mv * mv;
			mn = MIN(mn, mv);
			mx = MAX(mx, mv);
		}
		double mean = s / n;
		double sd = sqrt((s2 - n * mean * mean) / (n - 1));

		printk("VDD rep=%d mean_mV=%d.%d sd_mV=%d.%d min_mV=%d max_mV=%d n=%d\n", rep,
		       (int)mean, (int)(mean * 10) % 10, (int)sd, (int)(sd * 10) % 10, (int)mn,
		       (int)mx, n);
		k_msleep(1000);
	}
	return 0;
}
