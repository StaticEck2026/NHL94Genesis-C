#pragma once

#include "Slapshot/Core/Application.h"
#include "Slapshot/Core/Base.h"

// Include this header in exactly one translation unit of an executable that defines
// Slapshot::CreateApplication.
int main(int argc, char** argv)
{
	Slapshot::Log::Init();

	Slapshot::Application* app = Slapshot::CreateApplication({ argc, argv });
	if (!app)
	{
		Slapshot::Log::Shutdown();
		return 1;
	}
	app->Run();
	delete app;

	Slapshot::Log::Shutdown();
	return 0;
}
