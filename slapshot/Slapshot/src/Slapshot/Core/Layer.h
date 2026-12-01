#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/Core/Timestep.h"
#include "Slapshot/Events/Event.h"

#include <string>

namespace Slapshot {

	class Layer
	{
	public:
		Layer(const std::string& name = "Layer");
		virtual ~Layer() = default;

		virtual void OnAttach() {}
		virtual void OnDetach() {}
		virtual void OnUpdate(Timestep ts) { (void)ts; }
		virtual void OnEvent(Event& event) { (void)event; }

		const std::string& GetName() const { return m_DebugName; }
	protected:
		std::string m_DebugName;
	};

}
