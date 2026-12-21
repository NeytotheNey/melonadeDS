#include <pthread.h>
#include "JniEnvHandler.h"

typedef struct {
    JavaVM* vm;
} ThreadJniContext;

void DeferThreadDetach(JavaVM* vm) {
    static pthread_key_t thread_key;

    // Created once for all threads; its destructor detaches a thread from the JVM when the thread exits
    static auto runOnce = [] {
        const auto err = pthread_key_create(&thread_key, [] (void *threadSpecificContext) {
            if (threadSpecificContext) {
                ThreadJniContext* threadJniContext = (ThreadJniContext*) threadSpecificContext;
                threadJniContext->vm->DetachCurrentThread();
                delete threadJniContext;
            }
        });
        if (err) {
            // Failed to create TSD key
        }
        return 0;
    }();

    // The destructor runs only for a thread whose value isn't null
    const auto threadContext = pthread_getspecific(thread_key);
    if (!threadContext) {
        ThreadJniContext* threadJniContext = new ThreadJniContext {
                .vm = vm
        };
        if (pthread_setspecific(thread_key, threadJniContext)) {
            // Failed to set thread-specific value for key
        }
    }
}

JniEnvHandler::JniEnvHandler(JavaVM* vm) {
    this->vm = vm;
}

JNIEnv* JniEnvHandler::getCurrentThreadEnv()
{
    JNIEnv* env = nullptr;
    // Check if the current thread is attached to the VM
    auto getEnvResult = this->vm->GetEnv((void**) &env, JNI_VERSION_1_6);
    if (getEnvResult == JNI_EDETACHED) {
        if (vm->AttachCurrentThread(&env, NULL) == JNI_OK) {
            DeferThreadDetach(this->vm);
        }
    } else if (getEnvResult == JNI_EVERSION) {
        // Unsupported JNI version
    }
    return env;
}
