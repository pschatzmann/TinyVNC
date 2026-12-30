#pragma once
/**
 * @file TinyVNC.h
 * @brief VNC (RFB protocol, RFC 6143) for Arduino, drawn with TinyGPU.
 */
#include "TinyVNCConfig.h"
#include "TinyVNC/Client/VNCClient.h"
#include "TinyVNC/Server/LCDBoardVNC.h"

#if defined(ARDUINO) || defined(TINYVNC_AUTO_NAMESPACE)
using namespace tinyvnc;
#endif
