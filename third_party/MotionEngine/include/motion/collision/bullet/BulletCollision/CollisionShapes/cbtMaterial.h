#ifndef BT_MATERIAL_H
#define BT_MATERIAL_H

// Material class to be used by cbtMultimaterialTriangleMeshShape to store triangle properties
class cbtMaterial
{
	// public members so that materials can change due to world events
public:
	cbtScalar m_friction;
	cbtScalar m_restitution;
	int pad[2];

	cbtMaterial() {}
	cbtMaterial(cbtScalar fric, cbtScalar rest)
	{
		m_friction = fric;
		m_restitution = rest;
	}
};

#endif  // BT_MATERIAL_H
