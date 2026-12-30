#pragma once
/**
 * @file TinyVNCServer.h
 * @brief Just the VNC server without TinyGPU: the pixels are provided by any
 * other graphics library or by a callback. See VNCServer::write() and
 * VNCServer::setPixelSource().
 */
#include "TinyVNCConfig.h"
#include "TinyVNC/Common/VNCNetwork.h"
#include "TinyVNC/Server/VNCServer.h"

#if defined(ARDUINO) || defined(TINYVNC_AUTO_NAMESPACE)
using namespace tinyvnc;
#endif
