
#pragma once

#include <cmath>
#include <gtest/gtest.h>
#include <functional>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QStringList>
#include <QTemporaryDir>
#include <QVariant>

#include <algorithm>
#include <vector>

#include "bridge/healthreport.h"
#include "../core/plugin/packed_plugin.h"
#include "plugins/pluginstore.h"
#include "platform/urlwrite.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "../fakes/fake_control.h"
#endif
#include "bridge_support.h"
