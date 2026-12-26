#pragma once

#include <angelscript.h>

class asCObjectType;
class asCScriptFunction;

namespace asjit::bc::helpers {

int   AllocScriptObject(asSVMRegisters* regs, asCObjectType* objectType,
                        asCScriptFunction* constructor, const asDWORD* nextBc);
void* CreateScriptObject(asSVMRegisters* regs, asCObjectType* objectType);
void  AddRefScriptObject(void* object) noexcept;
void  ReleaseScriptObject(void* object);
void  RefCopyScriptObject(void** dst, void* src);
void  MoveScriptObject(void** dst, void** src);
void  ReleaseScriptFunction(void* func);
void  RefCopyScriptFunction(void** dst, void* src);
void  MoveScriptFunction(void** dst, void** src);
bool  TryScriptObjectCast(void* object, asCObjectType* targetType);
void* CopyBytesHelper(void* dst, const void* src, asUINT bytes) noexcept;

} // namespace asjit::bc::helpers
