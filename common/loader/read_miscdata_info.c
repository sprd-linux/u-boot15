//20220524,Added by zhu_jun for suport fastboot command:fastboot oem auth_start begin
#include <common.h>
#include <boot_mode.h>
#include <part_efi.h>
#include "loader_common.h"
#include <sprd_common_rw.h>
#include <miscdata_def.h>
//20220601,Added by zhu_jun for suport fastboot command:fastboot oem repair skuid get begin
extern int powp_size;
extern int atoi(const char *src);
//20220601,Added by zhu_jun for suport fastboot command:fastboot oem repair skuid get end

int tolower(int c)
{
    if (c >= 'A' && c <= 'Z')
    {
        return c + 'a' - 'A';
    }
    else
    {
        return c;
    }
}

int htoi(char s[])
{
    int i;
    int n = 0;

    for (i = 0; (s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'z') || (s[i] >='A' && s[i] <= 'Z');++i)
    {
        if (tolower(s[i]) > '9')
        {
            n = 16 * n + (10 + tolower(s[i]) - 'a');
        }
        else
        {
            n = 16 * n + (tolower(s[i]) - '0');
        }
    }
    return n;
}

int oem_repair_read_mmc_ex(const char *type, unsigned char *buf, int len) {
    uint32_t ret = -1;
    uint64_t miscdata_address;
    uint64_t miscdata_len;
    char t_ch;
    char miscdata_buf[1024] = {0};

    debugf("oem repair read mmc get type %s\n", type);

    if(!strcmp(type, "powp")) {
        miscdata_address = WT_POWP_OFFSET;
        miscdata_len = WT_POWP_LEN;
    }
    else {
        errorf("ERROR: unsupport repair type\n");
        return -1;
    }

    ret = common_raw_read("miscdata", miscdata_len, miscdata_address, miscdata_buf);
    if (ret) {
        errorf("partition <miscdata> read NV data error\n");
        return ret;
    }

OUT:
    debugf("oem_repair_read_mmc_ex read %s end\n", type);
    memcpy(buf, miscdata_buf, (len > 0) ? len : miscdata_len);

    return ret;
}

int oem_repair_write_mmc_ex(const char *type,unsigned char *buf) {
    int t_val=0;
    uint32_t ret = -1;
    uint64_t miscdata_address;
    uint64_t miscdata_len;
    char miscdata_buf[1024] = {0};

    debugf("oem repair write mmc get type %s\n", type);

    if(!strcmp(type, "powp")) {
        memcpy(miscdata_buf, buf, powp_size);
    }else{
        memcpy(miscdata_buf, buf, strlen(buf));
    }

    if(!strcmp(type, "powp")) {
        miscdata_address = WT_POWP_OFFSET;
        miscdata_len = WT_POWP_LEN;
    }
    else {
        errorf("ERROR: unsupport repair type\n");
        return -1;
    }
    debugf("miscdata_buf[0] is == %d, miscdata_len = %d\n", miscdata_buf[0], miscdata_len);
    ret = common_raw_write("miscdata", miscdata_len, (u64)0, miscdata_address, miscdata_buf);
    if (ret) {
        errorf("partition <miscdata> write NV data error\n");
        return ret;
    }

    debugf("oem_repair_write_mmc_ex write %s end\n", type);

EXIT:
    return ret;
}
