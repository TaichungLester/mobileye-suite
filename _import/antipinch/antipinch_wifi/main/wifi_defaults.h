#pragma once
// Provision the build locally; never commit the real fleet password.
#ifdef ESP_PLATFORM
#if __has_include("wifi_defaults_private.h")
#include "wifi_defaults_private.h"
#endif
#endif
#ifndef ADAS_FACTORY_WIFI_SSID
#define ADAS_FACTORY_WIFI_SSID ""
#endif
#ifndef ADAS_FACTORY_WIFI_PASSWORD
#define ADAS_FACTORY_WIFI_PASSWORD ""
#endif
_Static_assert(sizeof(ADAS_FACTORY_WIFI_SSID)<=33,"Factory SSID too long");
_Static_assert(sizeof(ADAS_FACTORY_WIFI_PASSWORD)<=64,"Factory password too long");
_Static_assert(sizeof(ADAS_FACTORY_WIFI_SSID)==1 || sizeof(ADAS_FACTORY_WIFI_PASSWORD)>=9,
               "Factory Wi-Fi must have a WPA2 password");
