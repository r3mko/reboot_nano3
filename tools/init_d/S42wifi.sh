#!/bin/sh

# Disable Wi-Fi power saving (avoids Realtek SDIO sleep stalls)
/sbin/iwconfig wlan0 power off

# Increase MAC retry limit for better stability under brief interference
/sbin/iwconfig wlan0 retry limit 15

# Disable Realtek internal power management
echo 0 > /sys/module/8189fs/parameters/rtw_power_mgnt
echo 0 > /sys/module/8189fs/parameters/rtw_smart_ps
echo 0 > /sys/module/8189fs/parameters/rtw_ips_mode

# Force SDIO device to stay active (prevent bus autosuspend)
echo on > /sys/bus/sdio/devices/mmc0:0001:1/power/control
