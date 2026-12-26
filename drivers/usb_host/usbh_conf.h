/**
  ******************************************************************************
  * @file    FatFs/FatFs_USBDisk/Inc/usbh_conf.h
  * @author  MCD Application Team
  * @brief   General low level driver configuration
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2017 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __USBH_CONF_H
#define __USBH_CONF_H

/* Includes ------------------------------------------------------------------*/
#include <zephyr/kernel.h>
#include "stm32f4xx.h"
#include <zephyr/sys/printk.h>
#include <stdlib.h>
#include <string.h>

uint32_t usb_hcint0_snapshot(void);

/* Exported types ------------------------------------------------------------*/
#define USBH_MAX_NUM_ENDPOINTS                2
#define USBH_MAX_NUM_INTERFACES               2
#define USBH_MAX_NUM_CONFIGURATION            1
#define USBH_MAX_NUM_SUPPORTED_CLASS          1
#define USBH_KEEP_CFG_DESCRIPTOR              0
#define USBH_MAX_SIZE_CONFIGURATION           0x200
#define USBH_MAX_DATA_BUFFER                  0x200
#define USBH_DEBUG_LEVEL                      3U
#define USBH_USE_OS                           0U
    
/* Exported constants --------------------------------------------------------*/
/* Exported macro ------------------------------------------------------------*/
/* CMSIS OS macros */   
#if (USBH_USE_OS == 1)
  #include "cmsis_os.h"
  #define   USBH_PROCESS_PRIO    osPriorityNormal
#endif

 /* Memory management macros */   
#define USBH_malloc               k_malloc
#define USBH_free                 k_free
#define USBH_memset               memset
#define USBH_memcpy               memcpy
    
 /* DEBUG macros */  
#if (USBH_DEBUG_LEVEL > 0)
#define  USBH_UsrLog(...)   printk(__VA_ARGS__);\
                            printk("\n");
#else
#define USBH_UsrLog(...)   
#endif 
                            
                            
#if (USBH_DEBUG_LEVEL > 1)

#define USBH_ErrLog(fmt, ...) \
    printk("ERROR: %s:%d %s(): " fmt "\n", \
           __FILE__, __LINE__, __func__, ##__VA_ARGS__)
#else
#define USBH_ErrLog(...)   
#endif

#if (USBH_DEBUG_LEVEL > 2)                         
#define  USBH_DbgLog(...)   printk("DEBUG : ") ;\
                            printk(__VA_ARGS__);\
                            printk("\n");
#else
#define USBH_DbgLog(...)                         
#endif
                            
/* Exported functions ------------------------------------------------------- */

#endif /* __USB_CONF_H */
