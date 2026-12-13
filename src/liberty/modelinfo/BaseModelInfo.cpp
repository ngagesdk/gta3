#include "common.h"

#include "templates.h"
#include "TxdStore.h"
#include "2dEffect.h"
#include "BaseModelInfo.h"
#include "ColModel.h"

CBaseModelInfo::CBaseModelInfo(ModelInfoType type)
{
	m_colModel = nil;
	m_twodEffects = nil;
	m_objectId = -1;
	m_refCount = 0;
	m_txdSlot = -1;
	m_type = type;
	m_num2dEffects = 0;
	m_bOwnsColModel = false;
#ifdef GTA_NGAGE
	m_ngColFreed = 0;
#endif
}

void
CBaseModelInfo::Shutdown(void)
{
	DeleteCollisionModel();
	DeleteRwObject();
	m_twodEffects = nil;
	m_num2dEffects = 0;
	m_txdSlot = -1;
}

void
CBaseModelInfo::DeleteCollisionModel(void)
{
	if(m_colModel && m_bOwnsColModel){
		if(m_colModel)
			delete m_colModel;
		m_colModel = nil;
	}
}

void CBaseModelInfo::SetColModel(CColModel *col, bool owns) {
	if (m_bOwnsColModel) {
		delete m_colModel;
	}
	m_colModel = col;
	m_bOwnsColModel = owns;
#ifdef GTA_NGAGE
	m_ngColFreed = 0;
#endif
}

#ifdef GTA_NGAGE
#include "FileLoader.h"
#include "ModelInfo.h"
// another island's collision model with no instance left: freed, read back
// from its .col file if anything asks for it again (Collision.cpp)
void
CBaseModelInfo::NgFreeColModel(void)
{
	if(m_colModel == nil || !m_bOwnsColModel) return;
	delete m_colModel;	// ~CColModel drops its volumes and cached triangles
	m_colModel = nil;
	m_bOwnsColModel = false;
	m_ngColFreed = 1;
}

CColModel*
CBaseModelInfo::NgReloadColModel(void)
{
	int32 id = -1;
	CModelInfo::GetModelInfo(m_name, &id);
	CColModel *col = id >= 0 ? CFileLoader::NgReloadColModel(id) : nil;
	if(col)
		SetColModel(col, true);	// clears m_ngColFreed
	else
		m_ngColFreed = 0;	// nothing to read: do not try again every call
	return col;
}
#endif

void
CBaseModelInfo::AddRef(void)
{
	m_refCount++;
	AddTexDictionaryRef();
}

void
CBaseModelInfo::RemoveRef(void)
{
	m_refCount--;
	RemoveTexDictionaryRef();
}

void
CBaseModelInfo::SetTexDictionary(const char *name)
{
	int slot = CTxdStore::FindTxdSlot(name);
	if(slot == -1)
		slot = CTxdStore::AddTxdSlot(name);
	m_txdSlot = slot;
}

void
CBaseModelInfo::AddTexDictionaryRef(void)
{
	CTxdStore::AddRef(m_txdSlot);
}

void
CBaseModelInfo::RemoveTexDictionaryRef(void)
{
	CTxdStore::RemoveRef(m_txdSlot);
}

void
CBaseModelInfo::Init2dEffects(void)
{
	m_twodEffects = nil;
	m_num2dEffects = 0;
}

void
CBaseModelInfo::Add2dEffect(C2dEffect *fx)
{
	if(m_twodEffects)
		m_num2dEffects++;
	else{
		m_twodEffects = fx;
		m_num2dEffects = 1;
	}
}

C2dEffect*
CBaseModelInfo::Get2dEffect(int n)
{
	if(m_twodEffects)
		return &m_twodEffects[n];
	else
		return nil;
}
