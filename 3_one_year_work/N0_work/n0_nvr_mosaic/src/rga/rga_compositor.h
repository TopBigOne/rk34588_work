//
// Created by DEV on 2026/11/26.
//


/**
 *用RGA 往一张大图里贴画面：把一帧缩放后贴进指定的格子
 */
#pragma once
#include "common/nv12_picture.h"

bool resizeNv12IntoRectByRga(const Nv12Picture& picture, const Nv12Picture& dstPicture, const PictureRect& dstRect);
