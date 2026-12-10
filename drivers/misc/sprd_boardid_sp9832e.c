#include <common.h>
#include <sprd_adc.h>
#include "otp_helper.h"
#include <configs/sp9832e_1h10_32b.h>
#define LB_GPIO    86
#define ADC_CHANNEL_FOR_NV    3
//tongxiang add for RF use
int rf_real_id =0;
typedef enum k_less {
	K32 = 0,
	K_LESS,
}k_less_t;

typedef enum crystal_type {
	VCTCXO = 0,
	DCXO,
	TSX,
	TCXO,
}crystal_type_t;

struct clock_table {
	k_less_t k32_less_data;
	crystal_type_t crystal_data;
};

static const struct clock_table clock_table[] = {
	{K_LESS, TSX},
	{K32, TCXO},
};

static const int adc2deltanv_table[] = {
	-1, /* reserved */
	-1, /* reserved */
	-1, /* reserved */
	-1, /* reserved */
	-1, /* reserved */
	-1, /* reserved */
	1, /* hw_ver01.nv */
	0 /* hw_ver00.nv */
};

extern int sprd_gpio_request(struct gpio_chip *chip, unsigned offset);
extern int sprd_gpio_direction_input(struct gpio_chip *chip, unsigned offset);
extern int sprd_gpio_get(struct gpio_chip *chip, unsigned offset);

static int gpio_state(unsigned int GPIO_NUM)
{
	int value = 0 ;

	sprd_gpio_request(NULL, GPIO_NUM);
	sprd_gpio_direction_input(NULL, GPIO_NUM);
	value = sprd_gpio_get(NULL,GPIO_NUM);

	if(value != 0)
	{
	/* value may be -EINVAL in theory when gpio num is wrong! */
		return 1;
	}
	else
	{
		return 0;
	}
}

static int get_adc_value_board(int channel)
{
	int adc_value = 0,vol = 0,level = 0;

	adc_value = pmic_adc_get_value_by_isen(channel,0,15,2000);
	vol = sprd_chan_small_adc_to_vol(channel, 0 , 0 ,adc_value);
	debugf("The voltage is = %d\n",vol);

	if (vol <= 0 || vol >= 1200) {
		errorf("vol is out of ranger [0~1200]\n");
		return -1;
	}


	if (vol >= 9 && vol <= 31)
		level = 0;
	if (vol >= 180 && vol <= 220)
		level = 1;
	if (vol >= 275 && vol <= 325)
		level = 2;
	if (vol >= 446 && vol <= 514)
		level = 3;
	if (vol >= 560 && vol <= 640)
		level = 4;
	if (vol >= 731 && vol <= 829)
		level = 5;
	if (vol >= 883 && vol <= 997)
		level = 6;
	if (vol >= 1054 && vol <= 1186)
		level = 7;

	debugf("level = %d\n",level);

	if(level < 0 || level > 7) {
		errorf("Adc value of rf band if is wrong, the rfboard.id will be set to -1\n");
		return -1;
	}

	return adc2deltanv_table[level];
}

static int get_clockid(void)
{
	unsigned int gpio_val = 0;

	gpio_val = gpio_state(LB_GPIO);

	return gpio_val;
}

/* Return rf band info */
int sprd_get_bandinfo(void)
{
	unsigned int adc_val = 0;
#ifdef CONFIG_SPROCOMM_RF_BAND_BY_GPIO
       unsigned int bit3 = 0, bit2 = 0, bit1 = 0, bit0 = 0;

       bit3 = !!gpio_state(CONFIG_SPROCOMM_RF_BAND_GPIO3);
       bit2 = !!gpio_state(CONFIG_SPROCOMM_RF_BAND_GPIO2);
       bit1 = !!gpio_state(CONFIG_SPROCOMM_RF_BAND_GPIO1);
       bit0 = !!gpio_state(CONFIG_SPROCOMM_RF_BAND_GPIO0);
       adc_val = (bit3 << 3) | (bit2 << 2) | (bit1 << 1) | bit0;
	   rf_real_id = adc_val;
	   //20220901，因为特殊，单独在软件这边修改，不建议后面继续这么改,add by tongxiang
	   if(adc_val==12)adc_val=0;
	   else if(adc_val==0)adc_val=1;
	   //20220901 end by tongxiang
       debugf("rfboard.id = %d, %d:%d:%d:%d rf_real_id=%d\n", adc_val, bit3, bit2, bit1, bit0,rf_real_id);
#else
	adc_val = get_adc_value_board(ADC_CHANNEL_FOR_NV);
	debugf("rfboard.id = %d\n", adc_val);
#endif
	return adc_val;
}


/*tongxiang add start,2022-09-23*/
/*
Retrun 0:singlesim  1:dualsim default:dualsim
*/
int sprd_get_siminfo(void)
{
	unsigned int gpio_val = 0;
	
	gpio_val = sprd_get_bandinfo();
	gpio_val = rf_real_id;
	switch(gpio_val) {
		case 2:
		case 14:
				return 0;                       
		case 0:
		case 12:
				return 1;
		default:
		return 1;
	}
}
/*tongxiang add end ,2020-07-22*/

/* Return crystal type */
int sprd_get_crystal(void)
{
	int id = get_clockid();

	return clock_table[id].crystal_data;
}

/* Return 32k less or not */
int sprd_get_32k(void)
{
/* sw auto-adaption */
#ifdef CONFIG_BOARD_ID
	int id = get_clockid();

	return clock_table[id].k32_less_data;
#else
/* dedicate definition */
#ifdef CONFIG_32K_TYPE
        return CONFIG_32K_TYPE;
#else
/* default setting */
        return K_LESS;
#endif
#endif
}

/* Return board id */
int sprd_get_boardid(void)
{
	return get_clockid();
}
