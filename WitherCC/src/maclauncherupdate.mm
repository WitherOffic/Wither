#import <AppKit/AppKit.h>
#import <Sparkle/Sparkle.h>
#if defined(__arm64__)
#include <arm_acle.h>
#endif
#include <QTimer>
#include "maclauncherupdate.h"
#include "macupdatepolicy.h"
#include "macupdateconfig.h"

namespace {
QString fromNative(NSString *value) { return value ? QString::fromUtf8(value.UTF8String) : QString{}; }
constexpr auto feed=WITHER_MAC_FEED;
constexpr auto arch=WITHER_MAC_ARCH;
constexpr auto key=WITHER_MAC_PUBKEY;
bool validItem(SUAppcastItem *item,bool signedFeed) {
    return MacUpdatePolicy::packageAllowed(signedFeed,QString::fromLatin1(arch),
        fromNative([NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"]),
        fromNative(item.versionString),fromNative(item.displayVersionString),
        fromNative(item.fileURL.absoluteString),fromNative(item.installationType),item.contentLength,
        item.macOsUpdate && item.channel.length==0,item.deltaUpdate || item.deltaUpdates.count>0);
}
}

@interface WitherUpdateDelegate : NSObject <SPUUpdaterDelegate>
@property(nonatomic) BOOL signedFeed;
@property(nonatomic,copy) NSString *approvedVersion;
@property(nonatomic,copy) NSString *approvedURL;
@property(nonatomic,copy) BOOL (^safeToRestart)(void);
@property(nonatomic,copy) void (^offer)(SUAppcastItem *);
@property(nonatomic,copy) void (^finish)(NSError *);
- (BOOL)mayInstallItem:(SUAppcastItem *)item;
@end

@implementation WitherUpdateDelegate
- (NSString *)feedURLStringForUpdater:(SPUUpdater *)updater {
    return [NSString stringWithUTF8String:feed];
}
- (BOOL)updaterShouldPromptForPermissionToCheckForUpdates:(SPUUpdater *)updater { return NO; }
- (NSSet<NSString *> *)allowedChannelsForUpdater:(SPUUpdater *)updater { return [NSSet set]; }
- (BOOL)updater:(SPUUpdater *)updater shouldDownloadReleaseNotesForUpdate:(SUAppcastItem *)item { return NO; }
- (void)updater:(SPUUpdater *)updater didFinishLoadingAppcast:(SUAppcast *)appcast {
    self.signedFeed=appcast.signingValidationStatus==SPUAppcastSigningValidationStatusSucceeded;
}
- (BOOL)mayInstallItem:(SUAppcastItem *)item {
    return validItem(item,self.signedFeed) &&
           [self.approvedVersion isEqualToString:item.versionString] &&
           [self.approvedURL isEqualToString:item.fileURL.absoluteString] && self.safeToRestart && self.safeToRestart();
}
- (BOOL)updater:(SPUUpdater *)updater shouldProceedWithUpdate:(SUAppcastItem *)item
        updateCheck:(SPUUpdateCheck)check error:(NSError **)error {
    if (check==SPUUpdateCheckUpdateInformation ? validItem(item,self.signedFeed) : [self mayInstallItem:item]) return YES;
    if (error) *error=[NSError errorWithDomain:@"top.witherlauncher.wither.update" code:1
        userInfo:@{NSLocalizedDescriptionKey:@"Wither could not verify the update or cannot restart safely."}];
    return NO;
}
- (void)updater:(SPUUpdater *)updater didFindValidUpdate:(SUAppcastItem *)item {
    if (!self.approvedVersion && validItem(item,self.signedFeed) && self.offer) self.offer(item);
}
- (void)updater:(SPUUpdater *)updater didFinishUpdateCycleForUpdateCheck:(SPUUpdateCheck)check error:(NSError *)error {
    if(self.finish) self.finish(error);
}
@end

@interface WitherUpdateDriver : SPUStandardUserDriver
@property(nonatomic,weak) WitherUpdateDelegate *wither;
@end
@implementation WitherUpdateDriver
- (void)showUpdateFoundWithAppcastItem:(SUAppcastItem *)item state:(SPUUserUpdateState *)state
        reply:(void (^)(SPUUserUpdateChoice))reply {
    if ([self.wither mayInstallItem:item]) reply(SPUUserUpdateChoiceInstall);
    else reply(SPUUserUpdateChoiceSkip);
}
- (void)showReadyToInstallAndRelaunch:(void (^)(SPUUserUpdateChoice))reply {
    // Skip cancels the prepared install. Dismiss would apply it on quit.
    WitherUpdateDelegate *gate=self.wither;
    reply(gate.approvedVersion && gate.signedFeed && gate.safeToRestart && gate.safeToRestart()
          ? SPUUserUpdateChoiceInstall : SPUUserUpdateChoiceSkip);
}
@end

struct MacLauncherUpdate::Native {
    SPUUpdater *__strong updater=nil;
    WitherUpdateDelegate *__strong delegate=nil;
    WitherUpdateDriver *__strong driver=nil;
    NSString *__strong offeredURL=nil;
};
MacLauncherUpdate::MacLauncherUpdate(std::function<bool()> restartAllowed,QObject *parent)
    : QObject(parent), restartAllowed_(std::move(restartAllowed)) {
    @autoreleasepool {
        NSBundle *bundle=NSBundle.mainBundle;
        if (![bundle.bundleIdentifier isEqualToString:@"top.witherlauncher.wither"] ||
            !MacUpdatePolicy::feedAllowed(fromNative([bundle objectForInfoDictionaryKey:@"SUFeedURL"]),QString::fromLatin1(arch)) ||
            fromNative([bundle objectForInfoDictionaryKey:@"SUPublicEDKey"])!=QString::fromLatin1(key) ||
            ![[bundle objectForInfoDictionaryKey:@"SURequireSignedFeed"] boolValue] ||
            ![[bundle objectForInfoDictionaryKey:@"SUVerifyUpdateBeforeExtraction"] boolValue]) return;
        auto native=std::make_unique<Native>();
        native->delegate=[WitherUpdateDelegate new];
        native->delegate.safeToRestart=^BOOL{ return restartAllowed_ && restartAllowed_(); };
        native->delegate.offer=^(SUAppcastItem *item) {
            version_=fromNative(item.versionString);
            native_->offeredURL=item.fileURL.absoluteString;
            ++revision_;
        };
        native->delegate.finish=^(NSError *error) {
            if (native_->delegate.approvedVersion) {
                native_->delegate.approvedVersion=nil;
                native_->delegate.approvedURL=nil;
                version_.clear();
                native_->offeredURL=nil;
                state_=error ? 8 : 3;
                // After a canceled/failed attempt only a new verified probe may
                // restore the green arrow. Never continue the old authorization.
                QTimer::singleShot(1500,this,&MacLauncherUpdate::check);
            } else {
                state_=version_.isEmpty() ? (native_->delegate.signedFeed ? 3 : 1) : 4;
            }
            emit changed();
        };
        native->driver=[[WitherUpdateDriver alloc] initWithHostBundle:bundle delegate:nil];
        native->driver.wither=native->delegate;
        native->updater=[[SPUUpdater alloc] initWithHostBundle:bundle applicationBundle:bundle
                                                  userDriver:native->driver delegate:native->delegate];
        native_=std::move(native);
        native_->updater.automaticallyChecksForUpdates=NO;
        native_->updater.automaticallyDownloadsUpdates=NO;
        if (![native_->updater startUpdater:nullptr]) native_.reset();
    }
}
MacLauncherUpdate::~MacLauncherUpdate() {
    if (!native_) return;
    native_->delegate.offer=nil;
    native_->delegate.finish=nil;
    native_->delegate.safeToRestart=nil;
    native_.reset();
}
bool MacLauncherUpdate::configured() const { return bool(native_); }
void MacLauncherUpdate::check() {
    if (!native_ || native_->updater.sessionInProgress) return;
    version_.clear(); native_->offeredURL=nil; native_->delegate.signedFeed=NO;
    state_=2; emit changed();
    [native_->updater checkForUpdateInformation];
}
bool MacLauncherUpdate::beginOnlineUpdate(quint32 requested) {
    if (!hasVerifiedOffer() || requested!=revision_ || native_->updater.sessionInProgress || !native_->updater.canCheckForUpdates)
        return false;
    if (!restartAllowed_ || !restartAllowed_()) { state_=8; emit changed(); return false; }
    native_->delegate.signedFeed=NO;
    native_->delegate.approvedVersion=[NSString stringWithUTF8String:version_.toUtf8().constData()];
    native_->delegate.approvedURL=native_->offeredURL;
    state_=9; emit changed();
    [native_->updater checkForUpdates];
    return true;
}
