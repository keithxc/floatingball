#pragma once
#include <QString>
#import <Foundation/Foundation.h>
namespace SystemStatusMac::Private {
inline QString mediaArtist(id artist, id album)
{
    id value = [artist isKindOfClass:[NSString class]] && [(NSString *)artist length] > 0 ? artist : album;
    return [value isKindOfClass:[NSString class]] ? QString::fromNSString((NSString *)value).trimmed() : QString();
}
}
