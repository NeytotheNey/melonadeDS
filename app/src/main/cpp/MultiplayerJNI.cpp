#include <jni.h>
#include <string>
#include "LanSession.h"
#include "MelonDS.h"

using MelonDSAndroid::getLanSession;

// Without a DS game there is no session, and each call here does nothing or returns an empty answer

namespace
{

// The app turns the number into its MultiplayerStatus
static_assert((int) MelonDSAndroid::LanState::Idle == 0 && (int) MelonDSAndroid::LanState::Lost == 5);

std::string toBytes(JNIEnv* env, jbyteArray text)
{
    std::string bytes(env->GetArrayLength(text), '\0');
    env->GetByteArrayRegion(text, 0, (jsize) bytes.size(), reinterpret_cast<jbyte*>(bytes.data()));
    return bytes;
}

// A name from the network can hold any bytes, which NewStringUTF would abort on
jbyteArray toByteArray(JNIEnv* env, const std::string& text)
{
    jbyteArray bytes = env->NewByteArray((jsize) text.size());
    if (bytes != nullptr)
        env->SetByteArrayRegion(bytes, 0, (jsize) text.size(), reinterpret_cast<const jbyte*>(text.data()));
    return bytes;
}

}

extern "C"
{

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonEmulator_isPlayingWithOthers(JNIEnv* env, jobject thiz)
{
    return MelonDSAndroid::isPlayingWithOthers();
}

JNIEXPORT jint JNICALL
Java_me_magnum_melonds_MelonEmulator_getMultiplayerStatus(JNIEnv* env, jobject thiz)
{
    auto session = getLanSession();
    return (jint) (session ? session->getState() : MelonDSAndroid::LanState::Idle);
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonEmulator_hostMultiplayer(JNIEnv* env, jobject thiz, jbyteArray playerName, jint maxPlayers)
{
    auto session = getLanSession();
    return session && session->host(toBytes(env, playerName), maxPlayers);
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonEmulator_joinMultiplayer(JNIEnv* env, jobject thiz, jbyteArray playerName, jbyteArray address)
{
    auto session = getLanSession();
    return session && session->join(toBytes(env, playerName), toBytes(env, address));
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_leaveMultiplayer(JNIEnv* env, jobject thiz)
{
    if (auto session = getLanSession())
        session->leave();
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonEmulator_startMultiplayerDiscovery(JNIEnv* env, jobject thiz)
{
    auto session = getLanSession();
    return session && session->startDiscovery();
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_stopMultiplayerDiscovery(JNIEnv* env, jobject thiz)
{
    if (auto session = getLanSession())
        session->stopDiscovery();
}

JNIEXPORT jobjectArray JNICALL
Java_me_magnum_melonds_MelonEmulator_getMultiplayerPlayers(JNIEnv* env, jobject thiz)
{
    auto session = getLanSession();
    auto players = session ? session->getPlayers() : std::vector<MelonDSAndroid::LanPlayer>();
    jclass playerClass = env->FindClass("me/magnum/melonds/domain/model/multiplayer/MultiplayerPlayer");
    jmethodID constructor = env->GetMethodID(playerClass, "<init>", "([BZZZI)V");
    jobjectArray result = env->NewObjectArray((jsize) players.size(), playerClass, nullptr);
    for (jsize i = 0; i < (jsize) players.size(); i++)
    {
        const auto& player = players[i];
        jbyteArray name = toByteArray(env, player.name);
        jobject item = env->NewObject(playerClass, constructor, name, (jboolean) player.isHost, (jboolean) player.isLocal, (jboolean) player.isConnecting, (jint) player.pingMs);
        env->SetObjectArrayElement(result, i, item);
        env->DeleteLocalRef(item);
        env->DeleteLocalRef(name);
    }
    return result;
}

JNIEXPORT jobjectArray JNICALL
Java_me_magnum_melonds_MelonEmulator_getMultiplayerGames(JNIEnv* env, jobject thiz)
{
    auto session = getLanSession();
    auto games = session ? session->getGames() : std::vector<MelonDSAndroid::LanGame>();
    jclass gameClass = env->FindClass("me/magnum/melonds/domain/model/multiplayer/MultiplayerGame");
    jmethodID constructor = env->GetMethodID(gameClass, "<init>", "([B[BII)V");
    jobjectArray result = env->NewObjectArray((jsize) games.size(), gameClass, nullptr);
    for (jsize i = 0; i < (jsize) games.size(); i++)
    {
        const auto& game = games[i];
        jbyteArray address = toByteArray(env, game.address);
        jbyteArray name = toByteArray(env, game.name);
        jobject item = env->NewObject(gameClass, constructor, address, name, (jint) game.playerCount, (jint) game.maxPlayers);
        env->SetObjectArrayElement(result, i, item);
        env->DeleteLocalRef(item);
        env->DeleteLocalRef(name);
        env->DeleteLocalRef(address);
    }
    return result;
}

}
