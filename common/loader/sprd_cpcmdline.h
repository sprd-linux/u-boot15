#ifndef _MODEM_COMMON_H_
#define _MODEM_COMMON_H_

#include <config.h>
#include <common.h>
#include <linux/string.h>


#define MAX_CP_CMDLINE_LEN  (200)

/*cp cmd define */

#define BOOT_MODE        "androidboot.mode"
#define CALIBRATION_MODE "calibration"
#define LTE_MODE         "ltemode"
#define AP_VERSION       "apv"
#define RF_BOARD_ID      "rfboard.id"
#define RF_HW_INFO       "hardware.version"
#define K32_LESS         "32k.less"
#define AUTO_TEST        "autotest"
#define CRYSTAL_TYPE    "crystal"
#define RF_HW_ID       "rfhw.id"
#define SIM_INFO       "androidboot.product.siminfo"
#define MODEM_BOOT_METHOD         "modemboot.method"
#define WCN_CLK_ID      "marlin.clktype"
#define CPCMDLINE       "cpcmdline"
#define PCB_VERSION	"pcb.version"
#define WIFI_MODE	"wifionly"
#define ANDROIDBOOT_HARDWARE		"androidboot.product.hardware.sku"
#define DATA_MODE	"dataonly"
#define SIM_MODE    "androidboot.product.hardware.sku"
#ifdef CONFIG_PMIC_CHIP_ID
#define PMIC_CHIP_ID        "androidboot.pmic.chipid"
#endif

#define CHIPUID          "chip.uid"
#define INVALID_BOARD_ID 0xFF

#ifdef CONFIG_SC9833
#define RF_CHIP_ID       "rf.type"
#endif
void cp_cmdline_fixup(void);
char *cp_getcmdline(void);

#endif // _MODEM_COMMON_H_

