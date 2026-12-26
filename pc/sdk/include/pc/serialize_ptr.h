#ifndef PC_SERIALIZE_PTR_H
#define PC_SERIALIZE_PTR_H

/* Relocates a 32-bit big-endian pointer field of a file that a Serialize stream reads in place. The game's
 * serialize_ptr takes the address of a host pointer and the offset it holds, so this passes a copy and stores the
 * result back in the field. Returns, as serialize_ptr does, whether the target still has to be visited. */

#include <pc/game_types.h>

#ifdef __cplusplus

namespace pc {

template <class Stream, class T>
inline int serializePtr(Stream& stream, BEPtr32<T>& field) {
  const Addr32 offset = field.raw();
  void* target = nullptr;
  const int visit =
      stream.serialize_ptr(&target, reinterpret_cast<void*>(static_cast<__UINTPTR_TYPE__>(offset)));
  if (offset)
    field.setRaw(toAddr32(target));
  return visit;
}

/* Turns a word of a loaded file into host order, or back. */
template <class T>
inline void swapInPlace(T& value) {
  value = readBE<T>(&value);
}

}  // namespace pc

#endif
#endif
