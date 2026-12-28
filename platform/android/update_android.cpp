// SPDX-License-Identifier: GPL-3.0-or-later
// The updater's system services on Android (platform/sdl/update_os.hpp): RA2Activity's update* methods (RA2Update.java).
#include "../sdl/update_os.hpp"

#include <SDL3/SDL_system.h>
#include <jni.h>

namespace {

// The activity's class (a thread of the game's own cannot find the app's classes by name) and one of its static methods.
struct Call {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass cls = nullptr;
    jmethodID method = nullptr;
    Call(const char *name, const char *signature)
    {
        jobject activity = env ? (jobject)SDL_GetAndroidActivity() : nullptr;
        if (!activity) return;
        cls = env->GetObjectClass(activity);
        env->DeleteLocalRef(activity);
        method = env->GetStaticMethodID(cls, name, signature);
        if (failed()) method = nullptr;
    }
    ~Call() { if (cls) env->DeleteLocalRef(cls); }
    bool failed()
    {
        if (!env->ExceptionCheck()) return false;
        env->ExceptionDescribe();
        env->ExceptionClear();
        return true;
    }
    std::string text(jobject s)     // (and frees it)
    {
        std::string out;
        if (!s) return out;
        if (const char *p = env->GetStringUTFChars((jstring)s, nullptr)) {
            out = p;
            env->ReleaseStringUTFChars((jstring)s, p);
        }
        env->DeleteLocalRef(s);
        return out;
    }
    jbyteArray bytes(std::string const &s)
    {
        jbyteArray a = env->NewByteArray((jsize)s.size());
        if (a) env->SetByteArrayRegion(a, 0, (jsize)s.size(), (const jbyte *)s.data());
        return a;
    }
};

}  // namespace

namespace update_os {

const char *package() { return "android-arm64"; }

std::string get(std::string const &url, std::function<bool(const char *, size_t)> const &sink)
{
    Call open("updateOpen", "(Ljava/lang/String;)Ljava/lang/Object;"), read("updateRead", "(Ljava/io/InputStream;)[B"),
        close("updateClose", "(Ljava/io/InputStream;)V");
    if (!open.method || !read.method || !close.method) return "the app's Java part is missing";
    JNIEnv *env = open.env;
    jstring address = env->NewStringUTF(url.c_str());
    jobject stream = env->CallStaticObjectMethod(open.cls, open.method, address);
    env->DeleteLocalRef(address);
    if (open.failed() || !stream) return "no connection";
    jclass string_class = env->FindClass("java/lang/String");
    bool is_text = env->IsInstanceOf(stream, string_class);
    env->DeleteLocalRef(string_class);
    if (is_text) return open.text(stream);
    std::string why, piece;
    for (;;) {
        jbyteArray a = (jbyteArray)env->CallStaticObjectMethod(read.cls, read.method, stream);
        if (read.failed() || !a) {
            why = "the connection broke";
            break;
        }
        jsize n = env->GetArrayLength(a);
        piece.resize((size_t)n);
        if (n) env->GetByteArrayRegion(a, 0, n, (jbyte *)&piece[0]);
        env->DeleteLocalRef(a);
        if (n == 0) break;
        if (!sink(piece.data(), piece.size())) {
            why = "stopped";
            break;
        }
    }
    env->CallStaticVoidMethod(close.cls, close.method, stream);
    close.failed();
    env->DeleteLocalRef(stream);
    return why;
}

bool verify(std::string const &point, std::string const &signature, std::string const &data)
{
    // The point as a SubjectPublicKeyInfo: id-ecPublicKey, prime256v1.
    static const unsigned char head[] = {0x30, 0x59, 0x30, 0x13, 0x06, 0x07, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01, 0x06,
                                         0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07, 0x03, 0x42, 0x00};
    Call check("updateVerify", "([B[B[B)Z");
    if (!check.method || point.size() != 65) return false;
    jbyteArray k = check.bytes(std::string((const char *)head, sizeof head) + point), s = check.bytes(signature), d = check.bytes(data);
    bool ok = k && s && d && check.env->CallStaticBooleanMethod(check.cls, check.method, k, s, d);
    if (check.failed()) ok = false;
    for (jbyteArray a : {k, s, d}) if (a) check.env->DeleteLocalRef(a);
    return ok;
}

std::string unpack(std::string const &, std::string const &) { return "not on this system"; }

std::string install_package(std::string const &path)
{
    Call install("updateInstall", "(Ljava/lang/String;)Ljava/lang/String;");
    if (!install.method) return "the app's Java part is missing";
    jstring p = install.env->NewStringUTF(path.c_str());
    jobject why = install.env->CallStaticObjectMethod(install.cls, install.method, p);
    install.env->DeleteLocalRef(p);
    if (install.failed()) return "Android's installer could not be started";
    return install.text(why);
}

int install_answer(std::string &why)
{
    Call answer("updateAnswer", "()Ljava/lang/String;");
    if (!answer.method) return 0;
    jobject text = answer.env->CallStaticObjectMethod(answer.cls, answer.method);
    if (answer.failed()) return 0;
    why = answer.text(text);
    return why.empty() ? 0 : 1;
}

}  // namespace update_os
