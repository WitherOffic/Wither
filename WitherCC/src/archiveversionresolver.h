#pragma once
#include "contenttransfer.h"
#include <functional>
using ArchiveVersionFilter=std::function<bool(const QString &)>;
using ArchiveVersionResolver=std::function<QString(const QString &game,const QString &loader,const QString &preferred,
                                                   const ArchiveVersionFilter &,ContentTransfer &)>;