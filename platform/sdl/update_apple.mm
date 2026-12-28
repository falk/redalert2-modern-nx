// SPDX-License-Identifier: GPL-3.0-or-later
// The updater's system services on the Mac, iPhone and iPad (update_os.hpp): NSURLSession, the Security framework,
// and on the Mac ditto, which made the package and keeps the app's signature whole.
#include "update_os.hpp"

#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include <TargetConditionals.h>

#if TARGET_OS_OSX
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#endif

@interface RA2UpdateGet : NSObject <NSURLSessionDataDelegate> {
@public
    std::function<bool(const char *, size_t)> const *sink;
    std::string why;
    dispatch_semaphore_t done;
}
@end

@implementation RA2UpdateGet
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task
    willPerformHTTPRedirection:(NSHTTPURLResponse *)response newRequest:(NSURLRequest *)request
    completionHandler:(void (^)(NSURLRequest *))handler
{
    (void)session, (void)task, (void)response;
    handler([request.URL.scheme.lowercaseString isEqualToString:@"https"] ? request : nil);
}
- (void)URLSession:(NSURLSession *)session dataTask:(NSURLSessionDataTask *)task didReceiveResponse:(NSURLResponse *)response
    completionHandler:(void (^)(NSURLSessionResponseDisposition))handler
{
    (void)session, (void)task;
    NSInteger code = [response isKindOfClass:NSHTTPURLResponse.class] ? ((NSHTTPURLResponse *)response).statusCode : 0;
    if (code != 200) why = "the server answered " + std::to_string((long)code);
    handler(code == 200 ? NSURLSessionResponseAllow : NSURLSessionResponseCancel);
}
- (void)URLSession:(NSURLSession *)session dataTask:(NSURLSessionDataTask *)task didReceiveData:(NSData *)data
{
    (void)session;
    if (!why.empty()) return;
    [data enumerateByteRangesUsingBlock:^(const void *bytes, NSRange range, BOOL *stop) {
        if ((*self->sink)((const char *)bytes, range.length)) return;
        self->why = "stopped";
        *stop = YES;
        [task cancel];
    }];
}
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task didCompleteWithError:(NSError *)error
{
    (void)session, (void)task;
    if (error && why.empty()) why = error.localizedDescription.UTF8String ?: "no connection";
    dispatch_semaphore_signal(done);
}
@end

namespace update_os {

const char *package()
{
#if TARGET_OS_OSX && defined(__aarch64__)
    return "mac-arm64";
#else
    return "";
#endif
}

std::string get(std::string const &url, std::function<bool(const char *, size_t)> const &sink)
{
    @autoreleasepool {
        NSURL *address = [NSURL URLWithString:[NSString stringWithUTF8String:url.c_str()]];
        if (![address.scheme isEqualToString:@"https"]) return "not an HTTPS address";
        RA2UpdateGet *g = [RA2UpdateGet new];
        g->sink = &sink;
        g->done = dispatch_semaphore_create(0);
        NSURLSessionConfiguration *c = NSURLSessionConfiguration.ephemeralSessionConfiguration;     // no cookies, no cache
        c.timeoutIntervalForRequest = 20;       // without any data
        c.waitsForConnectivity = NO;
        c.HTTPAdditionalHeaders = @{@"User-Agent": @"RA2-updater"};
        NSURLSession *session = [NSURLSession sessionWithConfiguration:c delegate:g delegateQueue:nil];
        [[session dataTaskWithURL:address] resume];
        dispatch_semaphore_wait(g->done, DISPATCH_TIME_FOREVER);
        [session finishTasksAndInvalidate];
        return g->why;
    }
}

bool verify(std::string const &point, std::string const &signature, std::string const &data)
{
    @autoreleasepool {
        NSDictionary *kind = @{(id)kSecAttrKeyType: (id)kSecAttrKeyTypeECSECPrimeRandom, (id)kSecAttrKeyClass: (id)kSecAttrKeyClassPublic};
        SecKeyRef key = SecKeyCreateWithData((__bridge CFDataRef)[NSData dataWithBytes:point.data() length:point.size()],
                                             (__bridge CFDictionaryRef)kind, nullptr);
        if (!key) return false;
        bool ok = SecKeyVerifySignature(key, kSecKeyAlgorithmECDSASignatureMessageX962SHA256,
                                        (__bridge CFDataRef)[NSData dataWithBytes:data.data() length:data.size()],
                                        (__bridge CFDataRef)[NSData dataWithBytes:signature.data() length:signature.size()], nullptr);
        CFRelease(key);
        return ok;
    }
}

std::string unpack(std::string const &archive, std::string const &folder)
{
#if TARGET_OS_OSX
    const char *argv[] = {"/usr/bin/ditto", "-x", "-k", archive.c_str(), folder.c_str(), nullptr};
    pid_t pid = 0;
    int status = 0;
    if (posix_spawn(&pid, argv[0], nullptr, nullptr, const_cast<char **>(argv), environ) != 0) return "ditto did not start";
    if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 0) return "ditto failed: is the disk full?";
    return "";
#else
    (void)archive, (void)folder;
    return "not on this system";
#endif
}

std::string install_package(std::string const &) { return "not on this system"; }
int install_answer(std::string &) { return 0; }

}  // namespace update_os
