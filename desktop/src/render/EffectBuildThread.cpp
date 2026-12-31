#include "render/EffectBuildThread.h"

#include <chrono>
#include <cstdio>
#include <string>
#include <utility>

#include <SDL.h>

#include "render/PassChain.h"

namespace Frontend
{

std::unique_ptr<ProgramList> BuildPrograms(ProgramSet set)
{
    const ProgramSetInfo& info = InfoOf(set);
    auto built = std::make_unique<ProgramList>();
    for (const char* shader : info.Shaders)
    {
        std::string name = shader;
        for (const std::string& define : info.Defines)
            name += "+" + define;
        const auto start = std::chrono::steady_clock::now();
        std::shared_ptr<Shader> program = CreateShaderProgramOrNull(FindShader(shader), ScreenColors::None, info.Defines);
        if (!program)
        {
            fprintf(stderr, "%s failed to build, so %s\n", name.c_str(), info.Failure);
            return nullptr;
        }
        built->push_back(std::move(program));
        printf("EFFECTBUILD: %s, %.1f ms\n", name.c_str(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
    // Another context only sees a program whole once it was finished here and is bound there afterwards, as every pass does (GL ES 3.2, D.3)
    glFinish();
    return built;
}

EffectBuildThread::EffectBuildThread(SDL_Window* window, void* context)
    : Window(window), Context(context)
{
    // Not at the first build, as a new thread that takes a context holds up every thread's GL in NVIDIA's driver
    if (Context)
        Worker = std::thread([this] { Run(); });
}

void EffectBuildThread::Start(std::shared_ptr<BackgroundTask> build)
{
    if (!Context)
    {
        build->Refuse();
        return;
    }
    {
        const std::lock_guard lock(Lock);
        Builds.push_back(std::move(build));
    }
    Wake.notify_one();
}

void EffectBuildThread::Stop()
{
    {
        const std::lock_guard lock(Lock);
        StopRequested = true;
    }
    Wake.notify_one();
    if (Worker.joinable())
        Worker.join();
}

void EffectBuildThread::Run()
{
    const bool hasContext = SDL_GL_MakeCurrent(Window, Context) == 0;
    if (!hasContext)
        fprintf(stderr, "EFFECTBUILD: no GL context for the thread (%s), so the UI thread builds the effects' programs\n", SDL_GetError());
    while (true)
    {
        std::shared_ptr<BackgroundTask> build;
        {
            std::unique_lock lock(Lock);
            Wake.wait(lock, [this] { return StopRequested || !Builds.empty(); });
            if (StopRequested)
                break;
            build = std::move(Builds.front());
            Builds.pop_front();
        }
        if (hasContext)
            build->Run();
        else
            build->Refuse();
    }
    if (hasContext)
        SDL_GL_MakeCurrent(Window, nullptr);
}

}
