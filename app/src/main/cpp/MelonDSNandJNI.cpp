#include <jni.h>
#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include "DSi_NAND.h"
#include "ROMManager.h"
#include "Platform.h"
#include "MelonDSAndroidConfiguration.h"
#include "MelonDS.h"
#include "RomIconBuilder.h"
#include "UriFileHandler.h"

#define NAND_INIT_OK 0
#define NAND_INIT_ERROR_ALREADY_OPEN 1
#define NAND_INIT_ERROR_BIOS7_NOT_FOUND 2
#define NAND_INIT_ERROR_NAND_FAILED 3

#define TITLE_IMPORT_OK 0
#define TITLE_IMPORT_NAND_NOT_OPEN 1
#define TITLE_IMPORT_ERROR_OPENING_FILE 2
#define TITLE_IMPORT_NOT_DSIWARE_TITLE 3
#define TITLE_IMPORT_TITLE_ALREADY_IMPORTED 4
#define TITLE_IMPORT_INSATLL_FAILED 5

const u32 DSI_NAND_FILE_CATEGORY = 0x00030004;

std::unique_ptr<melonDS::DSi_NAND::NANDImage> nand;
melonDS::DSi_NAND::NANDMount* nandMount;

jobject getTitleData(JNIEnv* env, u32 category, u32 titleId);

extern "C"
{
JNIEXPORT jint JNICALL
Java_me_magnum_melonds_MelonDSiNand_openNand(JNIEnv* env, jobject thiz, jobject emulatorConfiguration)
{
    if (nand)
        return NAND_INIT_ERROR_ALREADY_OPEN;

    // Only the DSi BIOS7 and NAND paths are used; the shared emulator configuration stays as a running or starting game set it
    MelonDSAndroid::EmulatorConfiguration configuration = MelonDSAndroidConfiguration::buildEmulatorConfiguration(env, emulatorConfiguration);

    auto bios7file = Platform::OpenFile(configuration.dsiBios7Path, melonDS::Platform::FileMode::Read);
    if (!bios7file)
        return NAND_INIT_ERROR_BIOS7_NOT_FOUND;

    u8 esKey[16];
    Platform::FileSeek(bios7file, 0x8308, melonDS::Platform::FileSeekOrigin::Start);
    Platform::FileRead(esKey, 16, 1, bios7file);
    Platform::CloseFile(bios7file);

    auto nandfile = Platform::OpenLocalFile(configuration.dsiNandPath, melonDS::Platform::FileMode::ReadWriteExisting);
    if (!nandfile)
        return false;

    nand = std::make_unique<melonDS::DSi_NAND::NANDImage>(nandfile, esKey);
    if (!*nand)
    {
        nand = nullptr;
        return NAND_INIT_ERROR_NAND_FAILED;
    }

    nandMount = new melonDS::DSi_NAND::NANDMount(*nand);

    return NAND_INIT_OK;
}

JNIEXPORT jobject JNICALL
Java_me_magnum_melonds_MelonDSiNand_listTitles(JNIEnv* env, jobject thiz)
{
    const u32 category = DSI_NAND_FILE_CATEGORY;
    std::vector<u32> titleList;
    nandMount->ListTitles(category, titleList);

    jclass listClass = env->FindClass("java/util/ArrayList");
    jmethodID listConstructor = env->GetMethodID(listClass, "<init>", "()V");
    jmethodID listAddMethod = env->GetMethodID(listClass, "add", "(ILjava/lang/Object;)V");
    jobject jniTitleList = env->NewObject(listClass, listConstructor);
    env->DeleteLocalRef(listClass);

    int index = 0;
    for (std::vector<u32>::iterator it = titleList.begin(); it != titleList.end(); it++)
    {
        u32 titleId = *it;
        jobject titleData = getTitleData(env, category, titleId);
        env->CallVoidMethod(jniTitleList, listAddMethod, index++, titleData);
        // The list holds its own reference, so free the local one before they pile up with many titles
        env->DeleteLocalRef(titleData);
    }

    return jniTitleList;
}

JNIEXPORT jint JNICALL
Java_me_magnum_melonds_MelonDSiNand_importTitle(JNIEnv* env, jobject thiz, jstring titleUri, jbyteArray tmdMetadata)
{
    if (!nand)
        return TITLE_IMPORT_NAND_NOT_OPEN;

    u32 titleId[2];

    const char* titlePath = env->GetStringUTFChars(titleUri, NULL);

    auto titleFile = Platform::OpenFile(titlePath, melonDS::Platform::FileMode::Read);
    if (!titleFile)
    {
        env->ReleaseStringUTFChars(titleUri, titlePath);
        return TITLE_IMPORT_ERROR_OPENING_FILE;
    }

    Platform::FileSeek(titleFile, 0x230, melonDS::Platform::FileSeekOrigin::Start);
    Platform::FileRead(titleId, 8, 1, titleFile);
    Platform::CloseFile(titleFile);

    if (titleId[1] != DSI_NAND_FILE_CATEGORY)
    {
        // Not a DSiWare title
        env->ReleaseStringUTFChars(titleUri, titlePath);
        return TITLE_IMPORT_NOT_DSIWARE_TITLE;
    }

    if (nandMount->TitleExists(titleId[1], titleId[0]))
    {
        // Title already exists
        env->ReleaseStringUTFChars(titleUri, titlePath);
        return TITLE_IMPORT_TITLE_ALREADY_IMPORTED;
    }

    jbyte* tmdBytes = env->GetByteArrayElements(tmdMetadata, NULL);
    auto titleMetadata = reinterpret_cast<melonDS::DSi_TMD::TitleMetadata*>(tmdBytes);

    nandMount->DeleteTitle(titleId[0], titleId[1]);
    bool result = nandMount->ImportTitle(titlePath, *titleMetadata, false);

    env->ReleaseStringUTFChars(titleUri, titlePath);
    env->ReleaseByteArrayElements(tmdMetadata, tmdBytes, 0);

    if (!result)
    {
        nandMount->DeleteTitle(titleId[0], titleId[1]);
        return TITLE_IMPORT_INSATLL_FAILED;
    }

    return TITLE_IMPORT_OK;
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonDSiNand_deleteTitle(JNIEnv* env, jobject thiz, jint titleId)
{
    if (nand)
        nandMount->DeleteTitle(DSI_NAND_FILE_CATEGORY, (u32) titleId);
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonDSiNand_importTitleFile(JNIEnv* env, jobject thiz, jint titleId, jint fileType, jstring fileUri)
{
    jboolean isFilePathCopy;
    const char* filePath = env->GetStringUTFChars(fileUri, &isFilePathCopy);

    bool result = nandMount->ImportTitleData(DSI_NAND_FILE_CATEGORY, (u32) titleId, fileType, filePath);

    if (isFilePathCopy)
        env->ReleaseStringUTFChars(fileUri, filePath);

    return result;
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonDSiNand_exportTitleFile(JNIEnv* env, jobject thiz, jint titleId, jint fileType, jstring fileUri)
{
    jboolean isFilePathCopy;
    const char* filePath = env->GetStringUTFChars(fileUri, &isFilePathCopy);

    bool result = nandMount->ExportTitleData(DSI_NAND_FILE_CATEGORY, (u32) titleId, fileType, filePath);

    if (isFilePathCopy)
        env->ReleaseStringUTFChars(fileUri, filePath);

    return result;
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonDSiNand_closeNand(JNIEnv* env, jobject thiz)
{
    if (!nand)
        return;

    nand = nullptr;
    delete nandMount;
}
}

jobject getTitleData(JNIEnv* env, u32 category, u32 titleId)
{
    // GetTitleInfo can fail or read short with no result, so a failed title shows as blank instead of as stack garbage
    u32 version;
    NDSHeader header {};
    NDSBanner banner {};

    nandMount->GetTitleInfo(category, titleId, version, &header, &banner);

    u32 iconData[32 * 32];
    MelonDSAndroid::BuildRomIcon(banner.Icon, banner.Palette, iconData);
    jbyteArray iconBytes = env->NewByteArray(32 * 32 * sizeof(u32));
    jbyte* iconArrayElements = env->GetByteArrayElements(iconBytes, NULL);
    memcpy(iconArrayElements, iconData, sizeof(iconData));
    env->ReleaseByteArrayElements(iconBytes, iconArrayElements, 0);

    jclass dsiWareTitleClass = env->FindClass("me/magnum/melonds/domain/model/DSiWareTitle");
    jmethodID dsiWareTitleConstructor = env->GetMethodID(dsiWareTitleClass, "<init>", "(Ljava/lang/String;Ljava/lang/String;J[BJJI)V");

    // The banner's UTF-16 goes to Java as is, so a bad surrogate can't throw; the producer follows the first newline
    const char16_t* englishTitleEnd = std::find(std::begin(banner.EnglishTitle), std::end(banner.EnglishTitle), u'\0');
    std::u16string_view englishTitle(banner.EnglishTitle, englishTitleEnd - banner.EnglishTitle);
    size_t newline = englishTitle.find(u'\n');
    std::u16string_view title = englishTitle.substr(0, newline);
    size_t producerStart = newline == std::u16string_view::npos ? englishTitle.size() : newline + 1;
    std::u16string_view producer = englishTitle.substr(producerStart);

    jstring jniTitle = env->NewString(reinterpret_cast<const jchar*>(title.data()), (jsize) title.size());
    jstring jniProducer = env->NewString(reinterpret_cast<const jchar*>(producer.data()), (jsize) producer.size());
    jobject titleObject = env->NewObject(
        dsiWareTitleClass,
        dsiWareTitleConstructor,
        jniTitle,
        jniProducer,
        (jlong) titleId,
        iconBytes,
        (jlong) header.DSiPublicSavSize,
        (jlong) header.DSiPrivateSavSize,
        header.AppFlags
    );
    env->DeleteLocalRef(jniTitle);
    env->DeleteLocalRef(jniProducer);
    env->DeleteLocalRef(iconBytes);
    env->DeleteLocalRef(dsiWareTitleClass);
    return titleObject;
}