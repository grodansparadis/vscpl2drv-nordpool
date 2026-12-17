// version.h
//
// The version of the VSCP Level II Nord Pool driver: year.month.patch. The patch
// number is raised by the "Update version" workflow on every push to main
// (scripts/update-version.sh).
//
// This file is part of the VSCP Project (https://www.vscp.org)
//
// The MIT License (MIT)
//
// Copyright (C) 2000-2026 Ake Hedman, the VSCP project <info@vscp.org>
//
// SPDX-License-Identifier: MIT
//

#ifndef VSCPL2DRV_NORDPOOL_VERSION_H
#define VSCPL2DRV_NORDPOOL_VERSION_H

#define MAJOR_VERSION 26
#define MINOR_VERSION 12
#define RELEASE_VERSION 1
#define BUILD_VERSION 0

#define VSCPL2DRV_NORDPOOL_STR2(x) #x
#define VSCPL2DRV_NORDPOOL_STR(x) VSCPL2DRV_NORDPOOL_STR2(x)
#define VSCPL2DRV_NORDPOOL_DISPLAY_VERSION                                                                                 \
  VSCPL2DRV_NORDPOOL_STR(MAJOR_VERSION) "." VSCPL2DRV_NORDPOOL_STR(MINOR_VERSION) "." VSCPL2DRV_NORDPOOL_STR(RELEASE_VERSION)

#define VSCPL2DRV_NORDPOOL_COPYRIGHT "Copyright (C) 2000-2026 Ake Hedman, the VSCP project, https://www.vscp.org"
#define VSCP_DLL_VENDOR "the VSCP project, https://www.vscp.org"

#endif
