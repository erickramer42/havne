
#pragma once

#include <gtest/gtest.h>

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantMap>

#include <iostream>
#include <utility>

#include "signals/obdbimport.h"
#include "../core/plugin/packed_plugin.h"
#include "plugins/pluginstore.h"
#include "bridge/sessionbridge.h"
#include "platform/storemigration.h"
#include <ecuio/core.h>
#include <ecuio/plugin.h>
#include <ecuio/profile.h>
#include <ecuio/signals.h>

#include "old_state.h"

using namespace old_state;
