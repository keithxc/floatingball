#include "systemstatus.h"
#include "systemstatus_mac_delivery_p.h"
#include "systemstatus_mac_media_p.h"
#import <Foundation/Foundation.h>
#include <dlfcn.h>

namespace SystemStatusMac {
void queryNowPlayingAsync(QObject *context,
                          std::function<void(const QString &title, const QString &artist,
                                             bool playing, bool visible)> cb)
{
    if (!cb) return;
    using GetInfoFn = void (*)(dispatch_queue_t, void (^)(CFDictionaryRef));
    using GetPlayingFn = void (*)(dispatch_queue_t, void (^)(Boolean));
    static void *mr = dlopen("/System/Library/PrivateFrameworks/MediaRemote.framework/MediaRemote", RTLD_LAZY);
    static GetInfoFn getInfo = mr ? reinterpret_cast<GetInfoFn>(dlsym(mr, "MRMediaRemoteGetNowPlayingInfo")) : nullptr;
    static GetPlayingFn getPlaying = mr ? reinterpret_cast<GetPlayingFn>(dlsym(mr, "MRMediaRemoteGetNowPlayingApplicationIsPlaying")) : nullptr;
    if (!getInfo) {
        cb({}, {}, false, false);
        return;
    }

    auto delivery = std::make_shared<Private::Delivery>(context);
    dispatch_queue_t q = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
    getInfo(q, ^(CFDictionaryRef info) {
        QString title;
        QString artist;
        bool playing = false;
        if (info) {
            NSDictionary *dict = (__bridge NSDictionary *)info;
            NSString *t = dict[@"kMRMediaRemoteNowPlayingInfoTitle"];
            id a = dict[@"kMRMediaRemoteNowPlayingInfoArtist"];

            NSNumber *rate = dict[@"kMRMediaRemoteNowPlayingInfoPlaybackRate"];
            if ([t isKindOfClass:[NSString class]]) title = QString::fromNSString(t).trimmed();
            artist = Private::mediaArtist(a, dict[@"kMRMediaRemoteNowPlayingInfoAlbum"]);
            if ([rate isKindOfClass:[NSNumber class]]) playing = (rate.doubleValue > 0.01);
        }
        const bool visible = !title.isEmpty();
        if (visible && getPlaying) {
            getPlaying(q, ^(Boolean isPlaying) {
                delivery->post([cb, title, artist, p = (playing || isPlaying), visible](QObject *) {
                    cb(title, artist, p, visible);
                });
            });
        } else {
            delivery->post([cb, title, artist, playing, visible](QObject *) {
                cb(title, artist, playing, visible);
            });
        }
    });
}

void sendMediaCommand(const QString &method)
{
    using SendCmdFn = Boolean (*)(unsigned int, CFDictionaryRef);
    static void *mr = dlopen("/System/Library/PrivateFrameworks/MediaRemote.framework/MediaRemote", RTLD_LAZY);
    static SendCmdFn sendCmd = mr ? reinterpret_cast<SendCmdFn>(dlsym(mr, "MRMediaRemoteSendCommand")) : nullptr;
    if (!sendCmd) return;
    // MRCommand: TogglePlayPause = 2, NextTrack = 4, PreviousTrack = 5
    unsigned int cmd = 2;
    if (method == QLatin1String("Next")) cmd = 4;
    else if (method == QLatin1String("Previous")) cmd = 5;
    sendCmd(cmd, nullptr);
}

} // namespace SystemStatusMac
