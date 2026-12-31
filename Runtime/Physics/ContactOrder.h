#pragma once

#include "Physics/PhysicsContact.h"

namespace SDEngine::Physics
{
    // 同じ形の組の接触を並べる順。a が b より前か。深いほうが前。
    // 入力の順でも、2 つの接触の a と b をそろって入れ替えても、結果は変わらない。
    // 接触をまとめるときの内部の順なので、物理の層を使う側のヘッダからは include しない。
    [[nodiscard]] bool IsContactBefore(const ContactInfo& a, const ContactInfo& b);
}
