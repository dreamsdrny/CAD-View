#include "FileSafety.h"
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <stdexcept>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace cad::io {
namespace {
QString resolved(const QString& path) {
    QFileInfo file(path);auto canonical=file.canonicalFilePath();
    if(!canonical.isEmpty())return QDir::cleanPath(canonical);
    auto parent=file.dir().canonicalPath();
    return QDir::cleanPath(parent.isEmpty()?file.absoluteFilePath():QDir(parent).filePath(file.fileName()));
}
}
bool sameFile(const QString& first,const QString& second) {
    if(first.isEmpty()||second.isEmpty())return false;
#ifdef Q_OS_WIN
    constexpr auto sensitivity=Qt::CaseInsensitive;
#else
    constexpr auto sensitivity=Qt::CaseSensitive;
#endif
    if(resolved(first).compare(resolved(second),sensitivity)==0)return true;
#ifdef Q_OS_WIN
    auto shortcutTarget=[](const QString& path){QFileInfo info(path);return info.isSymLink()?info.symLinkTarget():QString{};};
    auto aTarget=shortcutTarget(first),bTarget=shortcutTarget(second);
    if((!aTarget.isEmpty()&&resolved(aTarget).compare(resolved(second),sensitivity)==0)||
       (!bTarget.isEmpty()&&resolved(bTarget).compare(resolved(first),sensitivity)==0))return true;
    auto identity=[](const QString& path,BY_HANDLE_FILE_INFORMATION& info) {
        HANDLE handle=CreateFileW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()),0,
            FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
        if(handle==INVALID_HANDLE_VALUE)return false;
        bool ok=GetFileInformationByHandle(handle,&info);CloseHandle(handle);return ok;
    };
    BY_HANDLE_FILE_INFORMATION a{},b{};
    return identity(first,a)&&identity(second,b)&&a.dwVolumeSerialNumber==b.dwVolumeSerialNumber&&a.nFileIndexHigh==b.nFileIndexHigh&&a.nFileIndexLow==b.nFileIndexLow;
#else
    struct stat a{},b{};
    return ::stat(QFile::encodeName(first).constData(),&a)==0&&::stat(QFile::encodeName(second).constData(),&b)==0&&a.st_dev==b.st_dev&&a.st_ino==b.st_ino;
#endif
}
void protectSources(const Document& document,const QString& destination) {
    for(const auto& source:document.protectedSourcePaths)if(sameFile(source,destination))
        throw std::runtime_error("禁止覆盖生成图的原始源文件，请选择新的文件名。\n");
}
}
