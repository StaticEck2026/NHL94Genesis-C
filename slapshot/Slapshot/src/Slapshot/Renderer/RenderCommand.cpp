#include "Slapshot/Renderer/RenderCommand.h"

namespace Slapshot {

	Scope<RendererAPI> RenderCommand::s_RendererAPI;

	void RenderCommand::Init()
	{
		s_RendererAPI = RendererAPI::Create();
		SS_CORE_VERIFY(s_RendererAPI);
		s_RendererAPI->Init();
	}

	void RenderCommand::Shutdown()
	{
		s_RendererAPI.reset();
	}

}
