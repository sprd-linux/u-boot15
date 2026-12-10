#include "loader_common.h"
#include "spr_target.h"
#include <mmc.h>
#include <fat.h>
#if defined(CONFIG_OF_LIBFDT)
#include <libfdt.h>
#include <fdt_support.h>
#endif
#include <sprd_common_rw.h>
#include <linux/usb/usb_uboot.h>

#ifdef CONFIG_MINI_TRUSTZONE
#include "trustzone_def.h"
#endif

#ifdef CONFIG_MEM_LAYOUT_DECOUPLING
#include "cp_mem_decoupling.h"
#endif
#include "sprd_cpcmdline.h"
#include <asm/arch/sprd_reg.h>
#include <hwfeature.h>

#define DECOUPLING_INFO_PARTITION "modem"
#ifdef CONFIG_SUPPORT_NR
#define DECOUPLING_INFO_PARTITION_NRPHY "nrphy"
#define DECOUPLING_INFO_PARTITION_V3PHY "v3phy"
#define DECOUPLING_INFO_PARTITION_PHY "phy"
#endif
//20220531,Added by zhu_jun for suport fastboot command: fastboot getvar IMEI0/IMEI1 begin
#define WT_IMEI_LEN  15
#define PROTECT_EDL_OFFSET		(9 * 1024 + 2400)
#define PROTECT_EDL_SZ			344
char g_imei1_number[WT_IMEI_LEN];
char g_imei2_number[WT_IMEI_LEN];
//20220531,Added by zhu_jun for suport fastboot command: fastboot getvar IMEI0/IMEI1 end
unsigned char raw_header[8192];
unsigned int g_charger_mode = 0;

char serial_number_to_transfer[SP15_MAX_SN_LEN];
char protect_number_to_transfer[SP15_MAX_SN_LEN];
char protect_imei1[15];
char protect_imei1_str[8]={0};
char protect_imei1_back[15];
char protect_back_number_to_transfer[SP15_MAX_SN_LEN];
unsigned int protect_back_number = 0;

extern int charger_connected(void);
extern int POWP_flag_back;
extern void modem_entry(void);
extern char *bootcause_cmdline;
extern char *pwroffcause_cmdline;
int g_res_spbootcode_info = 0;

#ifdef CONFIG_TIME_STATISTIC
extern u32 tuboot_s;
extern u32 tuboot_e;
#endif

unsigned short calc_checksum(unsigned char *dat, unsigned long len)
{
	unsigned short num = 0;
	unsigned long chkSum = 0;
	while (len > 1) {
		num = (unsigned short)(*dat);
		dat++;
		num |= (((unsigned short)(*dat)) << 8);
		dat++;
		chkSum += (unsigned long)num;
		len -= 2;
	}
	if (len) {
		chkSum += *dat;
	}
	chkSum = (chkSum >> 16) + (chkSum & 0xffff);
	chkSum += (chkSum >> 16);
	return (~chkSum);
}

unsigned char _chkNVEcc(uint8_t *buf, uint64_t size, uint32_t checksum)
{
	uint16_t crc;

	crc = calc_checksum(buf, (unsigned long)size);
	printf("_chkNVEcc calcout 0x%x, org 0x%x\n", crc, (uint16_t)checksum);
	return (crc == (uint16_t) checksum);
}

static int findItem(uint32_t id, uint8_t * nvBuf, uint32_t nvLength, uint32_t * itemSize, uint32_t * itemPos)
{
    uint32_t offset = 4;
    uint16_t tmp[2];
	printf("nvBuf =0x%x;offset =0x%x;nvLength = 0x%x;*(uint16_t *) (nvBuf + offset)=0x%x;\n", nvBuf,offset,nvLength,*(uint16_t *) (nvBuf + offset));
    while (1) {
      if (*(uint16_t *) (nvBuf + offset) == 0xffff) {
		  printf("tongxiang *(uint16_t *) (nvBuf + offset)=0x%x;\n",*(uint16_t *) (nvBuf + offset));
        errorf("NV:findItem find the tail\n");
        break;
      }
      if (offset + sizeof(tmp) > nvLength) {
        errorf("NV:findItem Surpass the boundary of the part\r\n");
        break;
      }
      memcpy(tmp, nvBuf + offset, sizeof(tmp));
	  offset += sizeof(tmp);
      if (id == (uint32_t) tmp[0]) {
        *itemSize = (uint32_t) tmp[1];
        *itemPos = offset;
        printf("NV:findItem id = 0x%x\n", id);
		printf("*itemSize=0x%x;*itemPos=0x%x;strlen(*itemSize)=0x%x;\n", *itemSize,*itemPos,strlen(*itemSize));
        return 1;
      }
      offset += tmp[1];
      offset = (offset + 3) & 0xFFFFFFFC;
  }
  return 0;
}
void imeiConvNV2Str(unsigned char *nvImei, unsigned char *szImei) {
  int i;
  for (i = 0; i < 7; i++) {
    szImei[2 * i + 0] = ((nvImei[i] & 0xF0) >> 4) + '0';
    szImei[2 * i + 1] = (nvImei[i + 1] & 0x0F) + '0';
  }
  szImei[14] = ((nvImei[7] & 0xF0) >> 4) + '0';
}
void NV2StrConvimei(unsigned char *nvImei, unsigned char *szImei) {
  int i;
  for (i = 1; i < 8; i++) {
    nvImei[i] = ((szImei[2 * i - 1] - '0')& 0x0F)|(((szImei[2 * i] - '0') <<4 )&0xF0);
  }
  nvImei[0] = (((szImei[0] - '0') <<4 )&0xF0);
}
static unsigned short ___calc_checksum(unsigned char *dat, unsigned long len)
{
    unsigned short num = 0;
    uint32_t chkSum = 0;
    while (len > 1) {
        num = (unsigned short)(*dat);
        dat++;
        num |= (((unsigned short)(*dat)) << 8);
        dat++;
        chkSum += (uint32_t)num;
        len -= 2;
    }
    if (len) {
        chkSum += *dat;
    }
    chkSum = (chkSum >> 16) + (chkSum & 0xffff);
    chkSum += (chkSum >> 16);
    return (unsigned short)(~chkSum);
}
char *find_nv_value_by_id(uint32_t id)
{
    char *partition_name = "l_fixnv1_a";
    uint8_t header_buf[NV_HEAD_LEN] = {0x00};
    nv_header_t     *nv_header_p = NULL;
	nv_header_t *new_header_ptr = NULL;
    uint32_t nv_size = 0;
    int ret = 0;
    char *nv_buf = NULL;
    char imei_nvbuf[8] = {0};
    char imei_str[15] = {0};
    char imei_nvbuf2[8] = {0};
    char imei_str2[15] = {0};
    char imei_nvbuf3[8] = {0};
    char imei_str3[15] = {0};
	char imei_str4[15] = {0};
    char *backup_partition_name = _get_backup_partition_name(partition_name);
    uint32_t nv_item_size, nv_pos;
    memset(header_buf, 0x00, NV_HEAD_LEN);
	memset(imei_nvbuf2, 0x00, 8);
	memset(imei_str2, 0x00, 15);
	memset(imei_nvbuf3, 0x00, 8);
	memset(imei_str3, 0x00, 15);
	memset(imei_str4, 0x00, 15);
	memset(protect_imei1, 0x00, 15);
	memset(protect_imei1_str, 0x00, 8);
	memset(protect_imei1_back, 0x00, 15);
    if(common_raw_read(partition_name, NV_HEAD_LEN, (uint64_t)0, header_buf)) {
      ret = -1;
      errorf("fail to read nv header!, ret=%d\n",ret);
      return NULL;
    }
    nv_header_p = header_buf;
    if( nv_header_p->magic == NV_HEAD_MAGIC && nv_header_p->version == NV_VERSION) {
      nv_size = nv_header_p->len;
      nv_buf = malloc(nv_size);
      if (NULL == nv_buf) {
        ret = -2;
	errorf("no enough space for nv buffer,ret=%d\n",ret);
	return NULL;
      }
      memset(nv_buf, 0x0, nv_size);
      printf("nv_size = 0x%x\n", nv_size);
      common_raw_read(partition_name, (uint64_t)(nv_size), NV_HEAD_LEN, nv_buf);
      if(TRUE != fdl_check_crc(nv_buf, nv_size, nv_header_p->checksum)) {
        printf("main nv partition %s is damaged!\n", partition_name);
        memset(header_buf, 0x00, NV_HEAD_LEN);
	if (common_raw_read(backup_partition_name, NV_HEAD_LEN, (uint64_t)0, header_buf)) {
          ret = -3;
          errorf("fail to read nv header!\n");
	  free(nv_buf);
          return NULL;
        }
        nv_header_p = header_buf;
        if( nv_header_p->magic == NV_HEAD_MAGIC && nv_header_p->version == NV_VERSION) {
          free(nv_buf);
          nv_size = nv_header_p->len;
          nv_buf = malloc(nv_size);
	  if (NULL == nv_buf) {
            ret = -4;
            errorf("no enough space for nv buffer, ret=%d\n",ret);
            return NULL;
	  }
	  if (common_raw_read(backup_partition_name, (uint64_t)(nv_size), NV_HEAD_LEN, nv_buf)){
            free(nv_buf);
            ret = -5;
            errorf("fail to read backup nv header!,ret=%d\n",ret);
            return NULL;
          }
          if(TRUE != fdl_check_crc(nv_buf, nv_size, nv_header_p->checksum)) {
            free(nv_buf);
            ret = -6;
            errorf("main nv partition and bakup nv partition is damaged!,ret=%d\n",ret);
            return NULL;
          }
        } else {
          free(nv_buf);
          ret = -7;
          errorf("back up nv partition header error!magic = %#x,version = %d, ret=%d\n",
                          nv_header_p->magic, nv_header_p->version,ret);
          return NULL;
        }
      }
    } else {
      free(nv_buf);
      ret = -8;
      printf("The current nv partition is empty!,ret=%d\n",ret);
      return NULL;
    }
	printf("POWP_flag_back %d\n", POWP_flag_back);
    if (findItem(id, nv_buf, nv_size, &nv_item_size, &nv_pos)) {
      memcpy(imei_nvbuf, nv_buf + nv_pos, nv_item_size);
      printf("The current nv value=%s,nv_item_size=%d,nv_pos=%x\n",imei_nvbuf,nv_item_size,nv_pos);
	  if(!common_raw_read(partition_name, 8, NV_HEAD_LEN+nv_pos, imei_nvbuf2))
	  {
		 imeiConvNV2Str(imei_nvbuf2, imei_str2);
		 printf("The current imei_str2=%s,strlen(imei_str2)=%d\n",imei_str2,strlen(imei_str2));
	  }
	  if(POWP_flag_back==1)
	  {
			  if(id==0x5)
			  {
				  if(!common_raw_read("protect_data", (uint64_t)MISCDATA_IMEI1_SZ,(uint64_t)(MISCDATA_IMEI1_OFFSET),protect_imei1))
				  {
					  if(!strlen(protect_imei1))
					  {
							  printf("tong 1 read IMEI0 protect_data null.\n");
						  if(!common_raw_read("miscdata", (uint64_t)MISCDATA_IMEI1_SZ,(uint64_t)(MISCDATA_IMEI1_OFFSET),protect_imei1_back))
						  {
							  if(!strlen(protect_imei1_back))
							  {
									  printf("tong 1 read SN miscdata null.\n");
								  strcpy(protect_imei1_back, imei_str2);
								  if (common_raw_write("miscdata", (uint64_t)MISCDATA_IMEI1_SZ, (uint64_t)0,MISCDATA_IMEI1_OFFSET,protect_imei1_back))
								  {
									  printf("write protect_data imei  error.");
								  }
								  else{	  
									  printf("tong 1 SET IMEI to miscdata protect_imei_back SUCCESS \n");
								  }
							  }
							  else
							  {
								  printf("tong 1 read IMEI to miscdata protect_imei1_back =%s \n",protect_imei1_back);
								  /*
								  memset(protect_imei1_str, 0x00, 8);
								  NV2StrConvimei(protect_imei1_str,protect_imei1_back);
								  memcpy(nv_buf + nv_pos,protect_imei1_str, nv_item_size);
								  nv_buf[2]=nv_buf[2]+1;
								  nv_header_p->checksum = (uint32_t)___calc_checksum((unsigned char *)nv_buf, nv_size);
									  printf("check sum nv_header_p->checksum=%s\n",nv_header_p->checksum);
								  if (!common_raw_write(partition_name, (uint64_t)(nv_size), (uint64_t)0,NV_HEAD_LEN,nv_buf))
								  {
									  printf("tong 1 write l_fixnv1_a success nv_buf\n");
								  }
								  if (!common_raw_write(partition_name, NV_HEAD_LEN, (uint64_t)0,0,nv_header_p))
								  {
									  printf("tong 1 write l_fixnv1_a success nv_header_p\n");
								  }
								  */
							  }
						  }
					  }
					  else
					  {
						  printf("tong 1 read IMEI0 protect_data protect_imei1 =%s \n",protect_imei1);
						  /*
						  memset(protect_imei1_str, 0x00, 8);
						  NV2StrConvimei(protect_imei1_str,protect_imei1);
						  memcpy(nv_buf + nv_pos,protect_imei1_str, nv_item_size);
						  nv_buf[2]=nv_buf[2]+1;
						  nv_header_p->checksum = (uint32_t)___calc_checksum((unsigned char *)nv_buf, nv_size);
						  printf("check sum nv_header_p->checksum=%s\n",nv_header_p->checksum);
						  if (!common_raw_write(partition_name, (uint64_t)(nv_size), (uint64_t)0,NV_HEAD_LEN,nv_buf))
						  {
							  printf("tong 1 write l_fixnv1_a success nv_buf\n");
						  }
						  if (!common_raw_write(partition_name, NV_HEAD_LEN, (uint64_t)0,0,nv_header_p))
						  {
							  printf("tong 1 write l_fixnv1_a success nv_header_p\n");
						  }
						  */
					  }
				  }
			  }
			  else if(id==0x179)
			  {
				  if(!common_raw_read("protect_data", (uint64_t)MISCDATA_IMEI2_SZ,(uint64_t)(MISCDATA_IMEI2_OFFSET),protect_imei1))
				  {
					  if(!strlen(protect_imei1))
					  {
						  printf("tong 2 read SN protect_data null.\n");
						  if(!common_raw_read("miscdata", (uint64_t)MISCDATA_IMEI2_SZ,(uint64_t)(MISCDATA_IMEI2_OFFSET),protect_imei1_back))
						  {
							  if(!strlen(protect_imei1_back))
							  {
								  printf("tong 2 read SN miscdata null.\n");
								  strcpy(protect_imei1_back, imei_str2);
								  if (common_raw_write("miscdata", (uint64_t)MISCDATA_IMEI2_SZ, (uint64_t)0,MISCDATA_IMEI2_OFFSET,protect_imei1_back))
								  {
									  printf("tong 2 write protect_data imei  error.");
								  }	
								  else{  
									  printf("tong 2 SET IMEI to miscdata protect_imei_back SUCCESS \n");
								  }
							  }
							  else
							  {
								  printf("tong 2 read SN protect_data protect_imei1_back =%s \n",protect_imei1_back);
								  /*
								  memset(protect_imei1_str, 0x00, 8);
								  NV2StrConvimei(protect_imei1_str,protect_imei1_back);
								  memcpy(nv_buf + nv_pos,protect_imei1_str, nv_item_size);
								  nv_buf[2]=nv_buf[2]+1;
								  nv_header_p->checksum = (uint32_t)___calc_checksum((unsigned char *)nv_buf, nv_size);
								  printf("check sum nv_header_p->checksum=%s\n",nv_header_p->checksum);
								  if (!common_raw_write(partition_name, (uint64_t)(nv_size), (uint64_t)0,NV_HEAD_LEN,nv_buf))
								  {
									  printf("tong 2 write l_fixnv1_a success nv_buf\n");
								  }
								  if (!common_raw_write(partition_name, NV_HEAD_LEN, (uint64_t)0,0,nv_header_p))
								  {
									  printf("tong 2 write l_fixnv1_a success nv_header_p\n");
								  }
								  */
							  }
						  }
					  }
					  else
					  {
						  printf("tong 2 read IMEI to miscdata protect_imei1_back =%s \n",protect_imei1);
						  /*
						  memset(protect_imei1_str, 0x00, 8);
						  NV2StrConvimei(protect_imei1_str,protect_imei1);
						  memcpy(nv_buf + nv_pos,protect_imei1_str, nv_item_size);
						  nv_buf[2]=nv_buf[2]+1;
						  nv_header_p->checksum = (uint32_t)___calc_checksum((unsigned char *)nv_buf, nv_size);
						  printf("tong 2 check sum nv_header_p->checksum=%s\n",nv_header_p->checksum);
						  if (!common_raw_write(partition_name, (uint64_t)(nv_size), (uint64_t)0,NV_HEAD_LEN,nv_buf))
						  {
							  printf("tong 2 write l_fixnv1_a success nv_buf\n");
						  }
						  if (!common_raw_write(partition_name, NV_HEAD_LEN, (uint64_t)0,0,nv_header_p))
						  {
							  printf("tong 2 write l_fixnv1_a success nv_header_p\n");
						  }
						  */
					  }
				  }
			  }
		  /*
		  if(!common_raw_read(partition_name, 8, NV_HEAD_LEN+nv_pos, imei_nvbuf3))
		  {
			  imeiConvNV2Str(imei_nvbuf3, imei_str3);
			 printf("The current imei_str3=%s,strlen(imei_str3)=%d\n",imei_str3,strlen(imei_str3));
			 memset(imei_nvbuf2, 0x00, 8);
			 memset(imei_str2, 0x00, 15);
			 NV2StrConvimei(imei_nvbuf2, imei_str3);
			 
			 imeiConvNV2Str(imei_nvbuf2, imei_str2);
			 printf("The tongxiang current imei_str4=%s,strlen(imei_str4)=%d\n",imei_str2,strlen(imei_str2));
		  }*/
	  }
	  else 	if(POWP_flag_back==0)
	  {
		  imeiConvNV2Str(imei_nvbuf, imei_str4);
		  memset(imei_str3, 0x00, 15);
		  memcpy(imei_str3,imei_str4, 15);
		  printf("tong POWP_flag_back=%d,imei_str4=0x%s\n",POWP_flag_back,imei_str4);
		  if(id==0x5)
		  {
			  if (!common_raw_write("protect_data", (uint64_t)MISCDATA_IMEI1_SZ, (uint64_t)0,(uint64_t)(MISCDATA_IMEI1_OFFSET),imei_str3))
			  {
				  printf("tong set IMEI0 protect_data success.imei_str0=%s,strlen(imei_str3)=%d\n",imei_str3,strlen(imei_str3));
			  }
			  else
			  {
				  printf("tong set IMEI0 protect_data fail\n");
			  }
		  }
		  else if(id==0x179)
		  {
			  if (!common_raw_write("protect_data", (uint64_t)MISCDATA_IMEI2_SZ, (uint64_t)0,(uint64_t)(MISCDATA_IMEI2_OFFSET),imei_str3))
			  {
				  printf("tong set IMEI1 protect_data success.imei_str1=%s,strlen(imei_str3)=%d\n",imei_str3,strlen(imei_str3));
			  }
			  else
			  {
				 printf("tong set IMEI1 protect_data fail\n");
			  }
		  }
		  
	  }
	  
      imeiConvNV2Str(imei_nvbuf, imei_str);
	  if(strlen(protect_imei1_back))
	  {
		  memcpy(imei_str,protect_imei1_back, 15);
	  }
	  if(strlen(protect_imei1))
	  {
		  memcpy(imei_str,protect_imei1, 15);
	  }
	  if(strlen(imei_str)>15)
	  {
		  memset(imei_str3, 0x00, 15);
		  memcpy(imei_str3,imei_str, 15);
		  strcpy(imei_str,imei_str3);
	  }
      printf("The current imei_str0=%s,strlen(imei_str0)=%d\n",imei_str,strlen(imei_str));
    }
  free(nv_buf);
  return imei_str;
}
char *find_nv_value_by_id_b(uint32_t id)
{
    char *partition_name = "l_fixnv1_b";
    uint8_t header_buf[NV_HEAD_LEN] = {0x00};
    nv_header_t     *nv_header_p = NULL;
	nv_header_t *new_header_ptr = NULL;
    uint32_t nv_size = 0;
    int ret = 0;
    char *nv_buf = NULL;
    char imei_nvbuf[8] = {0};
    char imei_str[15] = {0};
    char imei_nvbuf2[8] = {0};
    char imei_str2[15] = {0};
    char imei_nvbuf3[8] = {0};
    char imei_str3[15] = {0};
	char imei_str4[15] = {0};
    char *backup_partition_name = _get_backup_partition_name(partition_name);
    uint32_t nv_item_size, nv_pos;
    memset(header_buf, 0x00, NV_HEAD_LEN);
	memset(imei_nvbuf2, 0x00, 8);
	memset(imei_str2, 0x00, 15);
	memset(imei_nvbuf3, 0x00, 8);
	memset(imei_str3, 0x00, 15);
	memset(imei_str4, 0x00, 15);
	memset(protect_imei1, 0x00, 15);
	memset(protect_imei1_str, 0x00, 8);
	memset(protect_imei1_back, 0x00, 15);
    if(common_raw_read(partition_name, NV_HEAD_LEN, (uint64_t)0, header_buf)) {
      ret = -1;
      errorf("fail to read nv header!, ret=%d\n",ret);
      return NULL;
    }
    nv_header_p = header_buf;
    if( nv_header_p->magic == NV_HEAD_MAGIC && nv_header_p->version == NV_VERSION) {
      nv_size = nv_header_p->len;
      nv_buf = malloc(nv_size);
      if (NULL == nv_buf) {
        ret = -2;
	errorf("no enough space for nv buffer,ret=%d\n",ret);
	return NULL;
      }
      memset(nv_buf, 0x0, nv_size);
      printf("nv_size l_fixnv1_b = 0x%x\n", nv_size);
      common_raw_read(partition_name, (uint64_t)(nv_size), NV_HEAD_LEN, nv_buf);
      if(TRUE != fdl_check_crc(nv_buf, nv_size, nv_header_p->checksum)) {
        printf("main nv partition l_fixnv1_b %s is damaged!\n", partition_name);
        memset(header_buf, 0x00, NV_HEAD_LEN);
	if (common_raw_read(backup_partition_name, NV_HEAD_LEN, (uint64_t)0, header_buf)) {
          ret = -3;
          errorf("fail to read nv header!\n");
	  free(nv_buf);
          return NULL;
        }
        nv_header_p = header_buf;
        if( nv_header_p->magic == NV_HEAD_MAGIC && nv_header_p->version == NV_VERSION) {
          free(nv_buf);
          nv_size = nv_header_p->len;
          nv_buf = malloc(nv_size);
	  if (NULL == nv_buf) {
            ret = -4;
            errorf("no enough space for nv buffer, ret=%d\n",ret);
            return NULL;
	  }
	  if (common_raw_read(backup_partition_name, (uint64_t)(nv_size), NV_HEAD_LEN, nv_buf)){
            free(nv_buf);
            ret = -5;
            errorf("fail to read backup nv header!,ret=%d\n",ret);
            return NULL;
          }
          if(TRUE != fdl_check_crc(nv_buf, nv_size, nv_header_p->checksum)) {
            free(nv_buf);
            ret = -6;
            errorf("main nv partition and bakup nv partition is damaged!,ret=%d\n",ret);
            return NULL;
          }
        } else {
          free(nv_buf);
          ret = -7;
          errorf("back up nv partition header error!magic = %#x,version = %d, ret=%d\n",
                          nv_header_p->magic, nv_header_p->version,ret);
          return NULL;
        }
      }
    } else {
      free(nv_buf);
      ret = -8;
      printf("The current nv_b partition is empty!,ret=%d\n",ret);
      return NULL;
    }
	printf("l_fixnv1_b POWP_flag_back  %d\n", POWP_flag_back);
    if (findItem(id, nv_buf, nv_size, &nv_item_size, &nv_pos)) {
      memcpy(imei_nvbuf, nv_buf + nv_pos, nv_item_size);
      printf("l_fixnv1_b The current nv value=%s,nv_item_size=%d,nv_pos=%x\n",imei_nvbuf,nv_item_size,nv_pos);
	  if(!common_raw_read(partition_name, 8, NV_HEAD_LEN+nv_pos, imei_nvbuf2))
	  {
		 imeiConvNV2Str(imei_nvbuf2, imei_str2);
		 printf("l_fixnv1_b The current imei_str2=%s,strlen(imei_str2)=%d\n",imei_str2,strlen(imei_str2));
	  }
	  if(POWP_flag_back==1)
	  {
			  if(id==0x5)
			  {
				  if(!common_raw_read("protect_data", (uint64_t)MISCDATA_IMEI1_SZ,(uint64_t)(MISCDATA_IMEI1_OFFSET),protect_imei1))
				  {
					  if(!strlen(protect_imei1))
					  {
						  printf("l_fixnv1_b sprocomm 1 read IMEI0 protect_data null.\n");
						  if(!common_raw_read("miscdata", (uint64_t)MISCDATA_IMEI1_SZ,(uint64_t)(MISCDATA_IMEI1_OFFSET),protect_imei1_back))
						  {
							  if(!strlen(protect_imei1_back))
							  {
									  printf("l_fixnv1_b sprocomm 1 read SN miscdata null.\n");
								  strcpy(protect_imei1_back, imei_str2);
								  if (common_raw_write("miscdata", (uint64_t)MISCDATA_IMEI1_SZ, (uint64_t)0,MISCDATA_IMEI1_OFFSET,protect_imei1_back))
								  {
									  printf("write protect_data imei  error.");
								  }
								  else{
									  printf("l_fixnv1_b sprocomm 1 SET IMEI to miscdata protect_imei_back SUCCESS \n");
								  }
							  }
							  else
							  {
								  printf("l_fixnv1_b sprocomm 1 read IMEI to miscdata protect_imei1_back =%s \n",protect_imei1_back);
								  memset(protect_imei1_str, 0x00, 8);
								  NV2StrConvimei(protect_imei1_str,protect_imei1_back);
								  memcpy(nv_buf + nv_pos,protect_imei1_str, nv_item_size);
								  nv_buf[2]=nv_buf[2]+1;
								  nv_header_p->checksum = (uint32_t)___calc_checksum((unsigned char *)nv_buf, nv_size);
									  printf("check sum nv_header_p->checksum=%s\n",nv_header_p->checksum);
								  if (!common_raw_write(partition_name, (uint64_t)(nv_size), (uint64_t)0,NV_HEAD_LEN,nv_buf))
								  {
									  printf("l_fixnv1_b sprocomm 1 write l_fixnv1_b sprocomm success nv_buf\n");
								  }
								  if (!common_raw_write(partition_name, NV_HEAD_LEN, (uint64_t)0,0,nv_header_p))
								  {
									  printf("l_fixnv1_b sprocomm 1 write l_fixnv1_b sprocomm success nv_header_p\n");
								  }
							  }
						  }
					  }
					  else
					  {
						  printf("l_fixnv1_b sprocomm 1 read IMEI0 protect_data protect_imei1 =%s \n",protect_imei1);
						  memset(protect_imei1_str, 0x00, 8);
						  NV2StrConvimei(protect_imei1_str,protect_imei1);
						  memcpy(nv_buf + nv_pos,protect_imei1_str, nv_item_size);
						  nv_buf[2]=nv_buf[2]+1;
						  nv_header_p->checksum = (uint32_t)___calc_checksum((unsigned char *)nv_buf, nv_size);
						  printf("check sum nv_header_p->checksum=%s\n",nv_header_p->checksum);
						  if (!common_raw_write(partition_name, (uint64_t)(nv_size), (uint64_t)0,NV_HEAD_LEN,nv_buf))
						  {
							  printf("l_fixnv1_b sprocomm 1 write l_fixnv1_b sprocomm success nv_buf\n");
						  }
						  if (!common_raw_write(partition_name, NV_HEAD_LEN, (uint64_t)0,0,nv_header_p))
						  {
							  printf("l_fixnv1_b sprocomm 1 write l_fixnv1_b sprocomm success nv_header_p\n");
						  }
					  }
				  }
			  }
			  else if(id==0x179)
			  {
				  if(!common_raw_read("protect_data", (uint64_t)MISCDATA_IMEI2_SZ,(uint64_t)(MISCDATA_IMEI2_OFFSET),protect_imei1))
				  {
					  if(!strlen(protect_imei1))
					  {
						  printf("l_fixnv1_b sprocomm 2 read SN protect_data null.\n");
						  if(!common_raw_read("miscdata", (uint64_t)MISCDATA_IMEI2_SZ,(uint64_t)(MISCDATA_IMEI2_OFFSET),protect_imei1_back))
						  {
							  if(!strlen(protect_imei1_back))
							  {
								  printf("l_fixnv1_b sprocomm 2 read SN miscdata null.\n");
								  strcpy(protect_imei1_back, imei_str2);
								  if (common_raw_write("miscdata", (uint64_t)MISCDATA_IMEI2_SZ, (uint64_t)0,MISCDATA_IMEI2_OFFSET,protect_imei1_back))
								  {
									  printf("l_fixnv1_b sprocomm 2 write protect_data imei  error.");
								  }
								  else{
									  printf("l_fixnv1_b sprocomm 2 SET IMEI to miscdata protect_imei_back SUCCESS \n");
								  }
							  }
							  else
							  {
								  printf("l_fixnv1_b sprocomm 2 read SN protect_data protect_imei1_back =%s \n",protect_imei1_back);
								  memset(protect_imei1_str, 0x00, 8);
								  NV2StrConvimei(protect_imei1_str,protect_imei1_back);
								  memcpy(nv_buf + nv_pos,protect_imei1_str, nv_item_size);
								  nv_buf[2]=nv_buf[2]+1;
								  nv_header_p->checksum = (uint32_t)___calc_checksum((unsigned char *)nv_buf, nv_size);
								  printf("check sum nv_header_p->checksum=%s\n",nv_header_p->checksum);
								  if (!common_raw_write(partition_name, (uint64_t)(nv_size), (uint64_t)0,NV_HEAD_LEN,nv_buf))
								  {
									  printf("l_fixnv1_b sprocomm 2 write l_fixnv1_b sprocomm success nv_buf\n");
								  }
								  if (!common_raw_write(partition_name, NV_HEAD_LEN, (uint64_t)0,0,nv_header_p))
								  {
									  printf("l_fixnv1_b sprocomm 2 write l_fixnv1_b sprocomm success nv_header_p\n");
								  }
							  }
						  }
					  }
					  else
					  {
						  printf("l_fixnv1_b sprocomm 2 read IMEI to miscdata protect_imei1_back =%s \n",protect_imei1);
						  memset(protect_imei1_str, 0x00, 8);
						  NV2StrConvimei(protect_imei1_str,protect_imei1);
						  memcpy(nv_buf + nv_pos,protect_imei1_str, nv_item_size);
						  nv_buf[2]=nv_buf[2]+1;
						  nv_header_p->checksum = (uint32_t)___calc_checksum((unsigned char *)nv_buf, nv_size);
						  printf("l_fixnv1_b sprocomm 2 check sum nv_header_p->checksum=%s\n",nv_header_p->checksum);
						  if (!common_raw_write(partition_name, (uint64_t)(nv_size), (uint64_t)0,NV_HEAD_LEN,nv_buf))
						  {
							  printf("l_fixnv1_b sprocomm 2 write l_fixnv1_a success nv_buf\n");
						  }
						  if (!common_raw_write(partition_name, NV_HEAD_LEN, (uint64_t)0,0,nv_header_p))
						  {
							  printf("l_fixnv1_b sprocomm 2 write l_fixnv1_a success nv_header_p\n");
						  }
					  }
				  }
			  }
	  }
	  else 	if(POWP_flag_back==0)
	  {
		  imeiConvNV2Str(imei_nvbuf, imei_str4);
		  memset(imei_str3, 0x00, 15);
		  memcpy(imei_str3,imei_str4, 15);
		  printf("l_fixnv1_b sprocomm POWP_flag_back=%d,imei_str4=0x%s\n",POWP_flag_back,imei_str4);
		  if(id==0x5)
		  {
			  if (!common_raw_write("protect_data", (uint64_t)MISCDATA_IMEI1_SZ, (uint64_t)0,(uint64_t)(MISCDATA_IMEI1_OFFSET),imei_str3))
			  {
				  printf("l_fixnv1_b sprocomm set IMEI0 protect_data success.imei_str0=%s,strlen(imei_str3)=%d\n",imei_str3,strlen(imei_str3));
			  }
			  else
			  {
				  printf("l_fixnv1_b sprocomm set IMEI0 protect_data fail\n");
			  }
		  }
		  else if(id==0x179)
		  {
			  if (!common_raw_write("protect_data", (uint64_t)MISCDATA_IMEI2_SZ, (uint64_t)0,(uint64_t)(MISCDATA_IMEI2_OFFSET),imei_str3))
			  {
				  printf("l_fixnv1_b sprocomm set IMEI1 protect_data success.imei_str1=%s,strlen(imei_str3)=%d\n",imei_str3,strlen(imei_str3));
			  }
			  else
			  {
				 printf("l_fixnv1_b sprocomm set IMEI1 protect_data fail\n");
			  }
		  }
	  }
      imeiConvNV2Str(imei_nvbuf, imei_str);
	  if(strlen(protect_imei1_back))
	  {
		  memcpy(imei_str,protect_imei1_back, 15);
	  }
	  if(strlen(protect_imei1))
	  {
		  memcpy(imei_str,protect_imei1, 15);
	  }
	  if(strlen(imei_str)>15)
	  {
		  memset(imei_str3, 0x00, 15);
		  memcpy(imei_str3,imei_str, 15);
		  strcpy(imei_str,imei_str3);
	  }
      printf("The current imei_str=%s,strlen(imei_str)=%d\n",imei_str,strlen(imei_str));
    }
  free(nv_buf);
  return imei_str;
}
char *get_product_imei1(void)
{
	//find_nv_value_by_id_b(0x5);
  return find_nv_value_by_id(0x5);
}
char *get_product_imei2(void)
{
	//find_nv_value_by_id_b(0x179);
  return find_nv_value_by_id(0x179);
}
/*modif to support the sp15 64 bit sn NO */
char *get_product_sn(void)
{
	SP09_PHASE_CHECK_T phase_check_sp09;
	SP15_PHASE_CHECK_T phase_check_sp15;
	uint32_t magic;

	memset(serial_number_to_transfer, 0x0, SP15_MAX_SN_LEN);
	memset(protect_number_to_transfer, 0x0, SP15_MAX_SN_LEN);
	strcpy(serial_number_to_transfer, "0123456789ABCDEF");
	printf("tong read SN POWP_flag_back=%d\n",POWP_flag_back);
	if(!common_raw_read("protect_data", (uint64_t)MISCDATA_PSN_SZ,(uint64_t)(MISCDATA_PSN_OFFSET),protect_number_to_transfer)&&POWP_flag_back==1)
	{
		if(!strlen(protect_number_to_transfer))
		{
		printf("tong read SN protect_data null.MISCDATA_PSN_OFFSET=%d MISCDATA_PSN_SZ=%d\n",MISCDATA_PSN_OFFSET,MISCDATA_PSN_SZ);
		}
		else
		{
			printf("xiang 1 read SN  protect_data success. protect_number_to_transfer=%s\n",protect_number_to_transfer);
		}
	}
	printf("tongxiang 2 get SP09_SPPH_MAGIC_NUMBER=0x%x,SP15_SPPH_MAGIC_NUMBER=0x%x\n",SP09_SPPH_MAGIC_NUMBER,SP15_SPPH_MAGIC_NUMBER);
	if (0 != common_raw_read(PRODUCTINFO_FILE_PATITION, sizeof(magic), (uint64_t)0, (char *)&magic)) {
		errorf("read miscdata error.\n");
		return serial_number_to_transfer;
	}
	if(magic == SP09_SPPH_MAGIC_NUMBER){
		printf("tongxiang 3 haha get magic=0x%x,sizeof(phase_check_sp09)=%d sizeof(phase_check_sp09.SN2)=%d phase_check_sp09.SN2=%s\n",magic,sizeof(phase_check_sp09),sizeof(phase_check_sp09.SN2),phase_check_sp09.SN2);
		if(common_raw_read(PRODUCTINFO_FILE_PATITION,sizeof(phase_check_sp09), (uint64_t)0, (char *)&phase_check_sp09)){
			printf("sp09 read miscdata error.\n");
			return serial_number_to_transfer;
		}
		if(strlen(phase_check_sp09.SN2)){
		//tongxiang add for change SN from protect_data start
		    if(POWP_flag_back==1)
			{
				if(strlen(protect_number_to_transfer))
				{
					memset(phase_check_sp09.SN2, 0x0, SP09_MAX_SN_LEN);
					strcpy(phase_check_sp09.SN2, protect_number_to_transfer);
					printf("tongxiang 6 get phase_check_sp09.SN2=%s protect_number_to_transfer=%s\n",(char *)&phase_check_sp09.SN2,protect_number_to_transfer);
				}
				else
				{
					if(!common_raw_read("miscdata", (uint64_t)MISCDATA_PSN_SZ,(uint64_t)(MISCDATA_PSN_OFFSET),protect_back_number_to_transfer))
					{
						if(!strlen(protect_back_number_to_transfer))
						{
						printf("tong read SN protect_back_number_to_transfer null.\n");
						memset(protect_back_number_to_transfer, 0x0, SP09_MAX_SN_LEN);
						strcpy(protect_back_number_to_transfer, phase_check_sp09.SN2);
							if (common_raw_write("miscdata", (uint64_t)MISCDATA_PSN_SZ, (uint64_t)0,(uint64_t)(MISCDATA_PSN_OFFSET),protect_back_number_to_transfer))
							{
								printf("write protect_data error.");
							}
							else{
								printf("tong SET SN protect_back_number_to_transfer SUCCESS %s\n",protect_back_number_to_transfer);
							}
						}
						else
						{
						printf("xiang back read SN  protect_back_number_to_transfer success. protect_back_number_to_transfer=%s\n",protect_back_number_to_transfer);
						memset(phase_check_sp09.SN2, 0x0, SP09_MAX_SN_LEN);
						memcpy(phase_check_sp09.SN2, protect_back_number_to_transfer, SP09_MAX_SN_LEN);
						printf("tongxiang 6 get phase_check_sp09.SN2=%s protect_back_number_to_transfer=%s\n",(char *)&phase_check_sp09.SN2,protect_back_number_to_transfer);
						}
					}
				}
			}
			else if(POWP_flag_back==0)
			{
				
				if (!common_raw_write("protect_data", (uint64_t)MISCDATA_PSN_SZ, (uint64_t)0,(uint64_t)(MISCDATA_PSN_OFFSET),phase_check_sp09.SN2))
				{
					printf("tong set SN protect_data success.phase_check_sp09.SN2,strlen(phase_check_sp09.SN2)=%d\n",phase_check_sp09.SN2,strlen(phase_check_sp09.SN2));
				}				
			}
			//tongxiang add for change SN from protect_data end
			memcpy(serial_number_to_transfer, phase_check_sp09.SN2, SP09_MAX_SN_LEN);
		}
	}else if(magic == SP15_SPPH_MAGIC_NUMBER){
		printf("tongxiang 5 get magic=0x%x sizeof(phase_check_sp15.SN2)=%d phase_check_sp15.SN2=%s\n",magic,sizeof(phase_check_sp15),sizeof(phase_check_sp15.SN2),(char *)&phase_check_sp15.SN2);
		if(common_raw_read(PRODUCTINFO_FILE_PATITION, sizeof(phase_check_sp15), (uint64_t)0 ,(char *)&phase_check_sp15)){
			printf("sp15 read miscdata error.\n");
			return serial_number_to_transfer;
		}
		if(strlen(phase_check_sp15.SN2)){
			//tongxiang add for change SN from protect_data start
		    if(POWP_flag_back==1)
			{
				if(strlen(protect_number_to_transfer))
				{
					memset(phase_check_sp15.SN2, 0x0, SP15_MAX_SN_LEN);
					strcpy(phase_check_sp15.SN2, protect_number_to_transfer);
					printf("tongxiang 6 get phase_check_sp15.SN2=%s protect_number_to_transfer=%s\n",(char *)&phase_check_sp15.SN2,protect_number_to_transfer);
				}
				else
				{
					if(!common_raw_read("miscdata", (uint64_t)MISCDATA_PSN_SZ,(uint64_t)(MISCDATA_PSN_OFFSET),protect_back_number_to_transfer))
					{
						if(!strlen(protect_back_number_to_transfer))
						{
							printf("tong read SN protect_back_number_to_transfer null.\n");
							memset(protect_back_number_to_transfer, 0x0, SP15_MAX_SN_LEN);
							strcpy(protect_back_number_to_transfer, phase_check_sp15.SN2);
							if (common_raw_write("miscdata", (uint64_t)MISCDATA_PSN_SZ, (uint64_t)0,(uint64_t)(MISCDATA_PSN_OFFSET),protect_back_number_to_transfer))
							{
								printf("write protect_data error.");
							}
							else{
								printf("tong SET SN protect_back_number_to_transfer SUCCESS %s\n",protect_back_number_to_transfer);
							}
						}
						else
						{
							memset(phase_check_sp15.SN2, 0x0, SP15_MAX_SN_LEN);
							memcpy(phase_check_sp15.SN2,protect_back_number_to_transfer, SP15_MAX_SN_LEN);
							printf("tongxiang 6 get phase_check_sp15.SN2=%s protect_back_number_to_transfer=%s\n",(char *)&phase_check_sp15.SN2,protect_back_number_to_transfer);
						}
					}
				}

			}
			else if(POWP_flag_back==0)
			{
				
				if (!common_raw_write("protect_data", (uint64_t)MISCDATA_PSN_SZ, (uint64_t)0,(uint64_t)(MISCDATA_PSN_OFFSET),phase_check_sp15.SN2))
				{
					printf("tong set SN protect_data success.phase_check_sp15.SN2,strlen(phase_check_sp15.SN2)=%d\n",phase_check_sp15.SN2,strlen(phase_check_sp15.SN2));
				}				
			}
			//tongxiang add for change SN from protect_data start
			memcpy(serial_number_to_transfer, phase_check_sp15.SN2, SP15_MAX_SN_LEN);
		}
	}
	return serial_number_to_transfer;
}

#ifdef CONFIG_FASTBOOT_SECURITY_DOWNLOAD
int set_product_sn(char *psn, int len)
{
	static const char *serialno_def = "0123456789ABCDEF";
	SP09_PHASE_CHECK_T phase_check_sp09;
	SP15_PHASE_CHECK_T phase_check_sp15;
	uint32_t magic;
	memset(protect_number_to_transfer, 0x0, SP15_MAX_SN_LEN);
	if(!common_raw_read("protect_data", (uint64_t)MISCDATA_PSN_SZ,(uint64_t)(MISCDATA_PSN_OFFSET),protect_number_to_transfer))
	{
		if(!strlen(protect_number_to_transfer))
		{
			printf("read SN protect_data null.");
			if(!common_raw_read("miscdata", (uint64_t)MISCDATA_PSN_SZ,(uint64_t)(MISCDATA_PSN_OFFSET),protect_back_number_to_transfer))
			{
				if(strlen(protect_back_number_to_transfer))
				{
					memcpy(protect_number_to_transfer,protect_back_number_to_transfer, strlen(protect_back_number_to_transfer));
					printf("tongxiang read miscdata success protect_back_number_to_transfer=%s\n",(char *)&phase_check_sp15.SN2,protect_back_number_to_transfer);
				}
			}
		}
		else
		{
			printf("tong 9 read SN protect_data success. protect_number_to_transfer=%s strlen(protect_number_to_transfer)\n",protect_number_to_transfer,strlen(protect_number_to_transfer));
		}
	}
	if (len < 0 || (len && !psn))
		return -1;

	if (0 != common_raw_read(PRODUCTINFO_FILE_PATITION, sizeof(magic),
			(uint64_t)0, (char *)&magic)) {
		errorf("read miscdata error.\n");
		return -1;
	}
	printf("tongxiang 10 set magic=0x%x,SP09_SPPH_MAGIC_NUMBER=0x%x,SP15_SPPH_MAGIC_NUMBER=0x%x\n",magic,SP09_SPPH_MAGIC_NUMBER,SP15_SPPH_MAGIC_NUMBER);
	if (magic == SP09_SPPH_MAGIC_NUMBER) {
		if (common_raw_read(PRODUCTINFO_FILE_PATITION, sizeof(phase_check_sp09),
				(uint64_t)0, (char *)&phase_check_sp09)) {
			errorf("sp09 read miscdata error.\n");
			return -1;
		}

		if (len > sizeof(phase_check_sp09.SN2)) {
			errorf("set length(%d) is larger than sp09 limit.\n", len);
			return -1;
		}
		printf("tongxiang 11 get magic=0x%x,sizeof(phase_check_sp09)=%d sizeof(phase_check_sp09.SN2)=%d\n",magic,sizeof(phase_check_sp09),sizeof(phase_check_sp09.SN2));
		memset(phase_check_sp09.SN2, 0, sizeof(phase_check_sp09.SN2));
		if (!len)
			memcpy(phase_check_sp09.SN2, serialno_def, strlen(serialno_def));
		else
			memcpy(phase_check_sp09.SN2, psn, len);
		if(POWP_flag_back==1)
		{
			if(strlen(protect_number_to_transfer))
			{
				memcpy(phase_check_sp09.SN2, protect_number_to_transfer, strlen(protect_number_to_transfer));
				printf("tongxiang 12 get phase_check_sp09.SN2=%s\n protect_number_to_transfer=%s",(char *)&phase_check_sp09.SN2,protect_number_to_transfer);
			}
		}
		if (common_raw_write(PRODUCTINFO_FILE_PATITION, sizeof(phase_check_sp09),
				(uint64_t)0, (uint64_t)0, (char *)&phase_check_sp09)) {
			errorf("sp09 write miscdata error.\n");
			return -1;
		}

		return 0;
	} else if(magic == SP15_SPPH_MAGIC_NUMBER) {
		if (common_raw_read(PRODUCTINFO_FILE_PATITION, sizeof(phase_check_sp15),
				(uint64_t)0 ,(char *)&phase_check_sp15)) {
			errorf("sp15 read miscdata error.\n");
			return -1;
		}
		printf("tongxiang 13 get magic=0x%x,sizeof(phase_check_sp15)=%d sizeof(phase_check_sp15.SN2)=%d\n",magic,sizeof(phase_check_sp15),sizeof(phase_check_sp15.SN2));
		if (len > sizeof(phase_check_sp15.SN2)) {
			errorf("set length(%d) is larger than sp15 limit.\n", len);
			return -1;
		}

		memset(phase_check_sp15.SN2, 0, sizeof(phase_check_sp15.SN2));
		if (!len)
			memcpy(phase_check_sp15.SN2, serialno_def, strlen(serialno_def));
		else
			memcpy(phase_check_sp15.SN2, psn, len);
		if(POWP_flag_back==1)
		{
			if(strlen(protect_number_to_transfer))
			{
				memcpy(phase_check_sp15.SN2, protect_number_to_transfer, strlen(protect_number_to_transfer));
				printf("tongxiang 14 get phase_check_sp15.SN2=%s\n protect_number_to_transfer=%s",(char *)&phase_check_sp15.SN2,protect_number_to_transfer);
			}
		}
		if (common_raw_write(PRODUCTINFO_FILE_PATITION, sizeof(phase_check_sp15),
				(uint64_t)0, (uint64_t)0, (char *)&phase_check_sp15)) {
			errorf("sp15 write miscdata error.\n");
			return -1;
		}

		return 0;
	} else {
		errorf("unsupport magic %x.\n", magic);
	}

	return -1;
}
#endif

void fdt_fixup_all(u8 *fdt_blob)
{
	uint32_t fdt_size;
	boot_img_hdr *hdr = raw_header;
	int err;
	char  *boot_mode_type_str;

	if (fdt_check_header(fdt_blob) != 0) {
		errorf("image is not a fdt\n");
	}

#ifdef CONFIG_SPLASH_SCREEN
	fdt_fixup_lcdid(fdt_blob);
	fdt_fixup_lcdname(fdt_blob);
	fdt_fixup_lcdbase(fdt_blob);
	fdt_fixup_lcdsize(fdt_blob);

	fdt_fixup_lcdbpix(fdt_blob);
#endif

	//fdt_fixup_dram_training(fdt_blob);
	fdt_fixup_ddr_size(fdt_blob);
	fdt_fixup_ro_boot_ramsize(fdt_blob);
	fdt_fixup_ddrsize_range(fdt_blob);
	fdt_fixup_hwfeature(fdt_blob);
	fdt_fixup_cpuinfo_hwfeature(fdt_blob);
	fdt_fixup_soc_module(fdt_blob);
	fdt_fixup_sysdump_uboot(fdt_blob);
	fdt_fixup_sysdump_magic(fdt_blob);
#ifdef CONFIG_SECURE_BOOT
	fdt_fixup_secureboot_param(fdt_blob);
#endif
	fdt_fixup_wdten(fdt_blob);
	fdt_fixup_dswdten(fdt_blob);
#ifdef CONFIG_NAND_BOOT
	fdt_fixup_mtd(fdt_blob);
#ifdef CONFIG_UBI_ATTACH_MTD
	fdt_fixup_ubi_ai(fdt_blob);
#endif
#endif
#ifdef CONFIG_MEM_LAYOUT_DECOUPLING
	char *modem_part = DECOUPLING_INFO_PARTITION;
#ifdef CONFIG_ANDROID_AB
	char temp[128];
	char *ab_slot = getenv("slot");
	if (ab_slot) {
		snprintf(temp, ARRAY_SIZE(temp), "%s%s", DECOUPLING_INFO_PARTITION, ab_slot);
		modem_part = temp;
	}
#endif
	fdt_fixup_cp_coupling_info(fdt_blob, modem_part);
#ifdef CONFIG_SUPPORT_NR
	fdt_fixup_cp_coupling_info(fdt_blob, DECOUPLING_INFO_PARTITION_NRPHY);
	fdt_fixup_cp_coupling_info(fdt_blob, DECOUPLING_INFO_PARTITION_V3PHY);
	fdt_fixup_cp_coupling_info(fdt_blob, DECOUPLING_INFO_PARTITION_PHY);
#endif
#endif

#if defined (CONFIG_SP_DDR_BOOT) && defined (CONFIG_MEM_LAYOUT_DECOUPLING)
	/* sp ddr boot info */
	g_res_spbootcode_info = fdt_fixup_sp_info(fdt_blob);
#endif

	/*max let cp_cmdline_fixup befor fdt_fixup_cp_boot*/
	cp_cmdline_fixup();
	fdt_fixup_cp_boot(fdt_blob);

	boot_mode_type_str = getenv("bootmode");
	if (NULL != boot_mode_type_str)
	{
		if(!strncmp(boot_mode_type_str, "sprdisk", 7)) {
			fdt_fixup_memleakon(fdt_blob);
		}
	}

	/*for verified boot*/
	fdt_fixup_verified_boot(fdt_blob);
	fdt_fixup_flash_lock_state(fdt_blob);
	fdt_fixup_serialno(fdt_blob);

#ifdef CONFIG_FASTBOOT_SECURITY_DOWNLOAD
	fdt_fixup_oem_repair(fdt_blob);
#endif
	fdt_fixup_chosen_bootargs_board_private(fdt_blob);

#ifdef CONFIG_SANSA_SECBOOT
	//fdt_fixup_socid(fdt_blob);
#endif

	/* for non iq mode, remove reserved iq memory from dtb */
	fdt_fixup_iq_reserved_mem(fdt_blob);

#ifdef CONFIG_BOARD_KERNEL_CMDLINE
	/* board kernel cmdline in header of boot.img */
	fdt_fixup_board_kernel_cmdline(fdt_blob);
	/* board kernel cmdline in header of vendorboot.img */
	fdt_fixup_board_kernel_cmdline_from_vendorboot(fdt_blob);
#endif

	fdt_fixup_dtbo_index(fdt_blob);
	/* if enabled, set loglevel = 7*/
	fdt_fixup_loglevel(fdt_blob);
	fdt_fixup_system_mount_part_num(fdt_blob);

	fdt_fixup_switch_storage_probe(fdt_blob);

#if (defined(CONFIG_GET_CPU_SERIAL_NUMBER) || defined(CONFIG_GET_CPU_SERIAL_NUMBER_NO_WD))
	fdt_fixup_cpu_serial_number(fdt_blob);
#endif

#ifdef DEBUG
	fdt_fixup_selinux_switch(fdt_blob);
#endif

#ifdef CONFIG_VBOOT_V2
    fdt_fixup_vboot(fdt_blob);
#endif

//sprocomm add begin
#ifdef SPR_COUNTRY_CODE_FEATURE_NATIVE
    fdt_fixup_countrycode(fdt_blob);
#endif
//end

#ifdef CONFIG_ANDROID_AB
	fdt_fixup_add_slot_suffix(fdt_blob);
	fdt_fixup_add_force_mode(fdt_blob);
#endif

#if defined(CONFIG_UFS) && defined(CONFIG_MMC)
	fdt_fixup_boot_device(fdt_blob);
#endif

	fdt_fixup_first_mode(fdt_blob);
	fdt_fixup_bootcause(fdt_blob);
	fdt_fixup_pwroffcause(fdt_blob);
	fdt_fixup_charger_parameters(fdt_blob);
	fdt_fixup_battery_id_parameters(fdt_blob);

#ifdef CONFIG_EMMC_WP
	fdt_fixup_protect_part(fdt_blob);
#endif

#ifdef DISABLE_UART
	extern int con_en;
	if(!con_en)
		fdt_close_console(fdt_blob);
#endif

#ifdef CONFIG_SENSOR_HUB_UBOOT
	fdt_fixup_sensor_name(fdt_blob);
#endif

	if(reboot_mode_check() != CMD_TOS_PANIC_MODE)
		fdt_fixup_tee_reserved_mem(fdt_blob);

	fdt_fixup_uboot_log_reserved(fdt_blob);

	fdt_fixup_startup_core(fdt_blob);

	fdt_fixup_vendor_init_flag(fdt_blob);

#ifdef CONFIG_CREATE_KASLR_SEED
	fdt_fixup_kaslr_seed(fdt_blob);
#endif
	return;
}

void fdt_fixup_all_x86(u8 *fdt_blob)
{
	uint32_t fdt_size;
	boot_img_hdr *hdr = raw_header;
	int err;
	char  *boot_mode_type_str;

	if (fdt_check_header(fdt_blob) != 0) {
		errorf("image is not a fdt\n");
	}

#ifdef CONFIG_SPLASH_SCREEN
	fdt_fixup_lcdid(fdt_blob);
	fdt_fixup_lcdname(fdt_blob);
	fdt_fixup_lcdbase(fdt_blob);
	fdt_fixup_lcdsize(fdt_blob);

	fdt_fixup_lcdbpix(fdt_blob);
#endif

	fdt_fixup_serialno(fdt_blob);

#ifdef CONFIG_MEM_LAYOUT_DECOUPLING
	fdt_fixup_cp_coupling_info(fdt_blob, DECOUPLING_INFO_PARTITION);
#ifdef CONFIG_SUPPORT_NR
	fdt_fixup_cp_coupling_info(fdt_blob, DECOUPLING_INFO_PARTITION_NRPHY);
	fdt_fixup_cp_coupling_info(fdt_blob, DECOUPLING_INFO_PARTITION_V3PHY);
	fdt_fixup_cp_coupling_info(fdt_blob, DECOUPLING_INFO_PARTITION_PHY);
#endif
#endif

	/*max let cp_cmdline_fixup befor fdt_fixup_cp_boot*/
	cp_cmdline_fixup();

	fdt_fixup_cp_boot(fdt_blob);

	/*for verified boot*/
	fdt_fixup_verified_boot(fdt_blob);
	fdt_fixup_flash_lock_state(fdt_blob);

	/* for non iq mode, remove reserved iq memory from dtb */
	fdt_fixup_iq_reserved_mem(fdt_blob);

	fdt_fixup_pmic_wa(fdt_blob);

#ifdef CONFIG_BOARD_KERNEL_CMDLINE
	/* board kernel cmdline in header of boot.img */
	fdt_fixup_board_kernel_cmdline(fdt_blob);
	/* board kernel cmdline in header of vendorboot.img */
	fdt_fixup_board_kernel_cmdline_from_vendorboot(fdt_blob);
#endif

	/* if enabled, set loglevel = 7*/
	fdt_fixup_loglevel(fdt_blob);
	fdt_fixup_system_mount_part_num(fdt_blob);

#ifdef CONFIG_VBOOT_V2
    fdt_fixup_vboot(fdt_blob);
#endif
}

#ifdef CONFIG_X86
static int start_linux_x86()
{
	struct boot_params *base_ptr;
	struct boot_img_hdr *boot_hdr = (void *)raw_header;
	uint64_t load_address = 0;
	char *bzImage_addr = KERNEL_ADR;
	ulong bzImage_size = 0;
	ulong initrd_addr = RAMDISK_ADR;
	ulong initrd_size = PAD_SIZE(boot_hdr->ramdisk_size, KERNL_PAGE_SIZE);
	int image_64bit = 0;

	printf("initrd_size: 0x%lx\n", initrd_size);
	disable_interrupts();
	wbinvd();

#ifndef CONFIG_ZEBU
	/*start modem CP */
	modem_entry();
#endif

	/* Setup board for maximum PC/AT Compatibility */
	setup_pcat_compatibility();
	/* Lets look for */
	base_ptr = load_zimage(bzImage_addr, bzImage_size, &load_address);

	if (!base_ptr) {
		puts("## Kernel loading failed ...\n");
		return -1;
	}
	if (setup_zimage(base_ptr, (char *)base_ptr + COMMAND_LINE_OFFSET,
			0, initrd_addr, initrd_size)) {
		puts("Setting up boot parameters failed ...\n");
		return -1;
	}
	image_64bit = image_check64(base_ptr);
	/* we assume that the kernel is in place */
	return boot_linux_kernel((ulong)base_ptr, load_address, image_64bit);
}
#endif

#ifdef CONFIG_ARM
static int start_linux(uchar *dt_addr)
{
#ifdef CONFIG_OF_LIBFDT
	void (*theKernel) (int zero, int arch, u32 params);
	theKernel = (void (*)(void *, int, int, int))KERNEL_ADR;

	/*disable all caches */
	cleanup_before_linux();

	/*start modem CP */
#ifndef CONFIG_ZEBU
	modem_entry();
#endif

#ifdef CONFIG_MINI_TRUSTZONE
	trustzone_entry(TRUSTZONE_ADR + 0x200);
#endif

#ifdef CONFIG_TIME_STATISTIC
	tuboot_e = SCI_GetTickCount();
	/* append to bootargs */
	if (fdt_fixup_timeconsuming(dt_addr)) {
		errorf("failed to append timeconsuming to bootargs\n");
	}
#endif

	/* jump to kernel with register set */
	theKernel(0, machine_arch_type, (u32)dt_addr);
#else
	void (*theKernel) (int zero, int arch, u32 params);
	u32 machine_type = 0;

	machine_type = machine_arch_type;	/* get machine type */
	theKernel = (void (*)(int, int, u32))KERNEL_ADR;	/* set the kernel address */

	/*start modem CP */
	cp_cmdline_fixup();

	/*disable all caches */
	cleanup_before_linux();

	/*start modem CP */
	modem_entry();

#ifdef CONFIG_TIME_STATISTIC
	tuboot_e = SCI_GetTickCount();
	/* append to bootargs */
	if (fdt_fixup_timeconsuming(dt_addr)) {
		errorf("failed to append timeconsuming to bootargs\n");
	}
#endif

	/* jump to kernel with register set */
	theKernel(0, machine_type, VLX_TAG_ADDR);
#endif /*CONFIG_OF_LIBFDT */
	while (1) ;
	return 0;
}
#endif
static int start_linux_armv8(uchar *dt_addr)
{
	void (*theKernel) (void *dtb_addr, int zero, int arch, int reserved);
	theKernel = (void (*)(void *, int, int, int))KERNEL_ADR;

	/*before switch to el2,flush all cache */
	/*FIXME: cleanup_before_linux() will cause panic here, we need to find the solution*/
	flush_dcache_range(CONFIG_SYS_SDRAM_BASE, CONFIG_SYS_SDRAM_END);
#ifdef CONFIG_DUAL_DDR
	flush_dcache_range(CONFIG_SYS_SDRAM_BASE2, CONFIG_SYS_SDRAM_END2);
#endif

	/*sharkle and sharklj1 need disable mmu and cache before jump into kernel*/
	cleanup_before_linux();

#ifndef CONFIG_ZEBU
	/*start modem CP */
	modem_entry();
#endif

#ifdef CONFIG_MINI_TRUSTZONE
	trustzone_entry(TRUSTZONE_ADR + 0x200);
#endif

#ifdef CONFIG_TIME_STATISTIC
	tuboot_e = SCI_GetTickCount();
	/* append to bootargs */
	if (fdt_fixup_timeconsuming(dt_addr)) {
		errorf("failed to append timeconsuming to bootargs\n");
	}
#endif

	/*kernel must run in el2, so here switch to el2 */
	armv8_switch_to_el2();
	theKernel(dt_addr, 0, 0, 0);

	/*never enter here*/
	while (1) ;
	return 0;
}

extern uint32_t uboot_start_time;
extern int read_mux_cfg_flag(void);

void vlx_entry(uchar *dt_addr)
{
#ifdef CONFIG_FASTBOOT_SECURITY_DOWNLOAD
	/* clear reboot-edl flag if necessary */
	if (!fb_check_reboot_edl(NULL)) {
		(void)fb_require_reboot_edl(0);
	}
#endif

	char *bootmode = getenv("bootmode");
	//char repair_mode[344]={0};
	uint32_t consume_time;

	consume_time = SCI_GetTickCount() - uboot_start_time;
	printf("enter mode %s, consume time: %dms, boot_reason: %s,pwroff_reason: %s\n",
		!bootmode ? "normal" : bootmode, consume_time,
		!bootcause_cmdline ? "Bootcause hasn't been set yet" : bootcause_cmdline,
		!pwroffcause_cmdline ? "pwroffcause hasn't been set yet" : pwroffcause_cmdline);
/*
	printf("Sprocomm 1 vlx_entry write repair success\n");
	if ((strcmp("normal", bootmode) == 0))
	{
			printf("Sprocomm 2 vlx_entry write repair success\n");
			if (!common_raw_write("miscdata", (uint64_t)PROTECT_EDL_SZ, (uint64_t)0, (uint64_t)PROTECT_EDL_OFFSET,repair_mode)) {
					printf("Sprocomm 3 vlx_entry write repair success\n");
			}
	}
*/
	/* the last time to write log */
	write_log_last();

#ifdef DFS_ON_ARM7
	cp_dfs_param_for_arm7();
#endif

	/*shutdown usb ldo, can't shutdown it in the ldo_sleep.c because download mode must use usb */
	/*if USB opens Pin mux config in chipram, can't shutdown usb ldo */

#ifdef CONFIG_USBPINMUX
	if (!read_mux_cfg_flag()) {
		usb_driver_exit();
		printf("usb_pin_mux config is closed!\n");
	}
#else
	usb_driver_exit();
#endif

#ifdef CONFIG_ARM64
	smp_kick_all_cpus();
	start_linux_armv8(dt_addr);
#endif
#ifdef CONFIG_ARM
	start_linux(dt_addr);
#endif
#ifdef CONFIG_X86
	start_linux_x86();
#endif
}
