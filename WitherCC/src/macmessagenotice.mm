#include "macmessagenotice.h"

#include <cstddef>
#import <AppKit/AppKit.h>
#import <UserNotifications/UserNotifications.h>

void MacMessageNotice::requestPermission()
{
    auto *center = UNUserNotificationCenter.currentNotificationCenter;
    [center requestAuthorizationWithOptions:UNAuthorizationOptionAlert | UNAuthorizationOptionSound
        completionHandler:^(BOOL granted, NSError *error) {
        (void)granted;
        (void)error;
    }];
}

void MacMessageNotice::post(bool english,bool sound)
{
    auto *center = UNUserNotificationCenter.currentNotificationCenter;
    [center getNotificationSettingsWithCompletionHandler:^(UNNotificationSettings *settings) {
        if (settings.authorizationStatus != UNAuthorizationStatusAuthorized) return;
        auto *content = [[UNMutableNotificationContent alloc] init];
        content.title = @"Wither";
        content.body = english ? @"New message in Wither" : @"Новое сообщение в Wither";
        if (sound && settings.soundSetting == UNNotificationSettingEnabled)
            content.sound = UNNotificationSound.defaultSound;
        auto *request = [UNNotificationRequest requestWithIdentifier:NSUUID.UUID.UUIDString
            content:content trigger:nil];
        [center addNotificationRequest:request withCompletionHandler:nil];
    }];
}

bool MacMessageNotice::playNative(const char *wav,std::size_t size)
{
    @autoreleasepool {
        static NSSound *sample = [wav,size]() -> NSSound * {
            if (!wav || !size) return nil;
            NSData *data = [NSData dataWithBytes:wav length:NSUInteger(size)];
            return [[NSSound alloc] initWithData:data];
        }();
        return sample != nil && (sample.playing || [sample play]);
    }
}
