#include "Slapshot/Scene/Entity.h"

namespace Slapshot {

	Entity::Entity(EntityHandle handle, Scene* scene)
		: m_EntityHandle(handle), m_Scene(scene)
	{
	}

}
