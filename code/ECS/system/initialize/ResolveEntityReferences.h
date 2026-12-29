#pragma once
#include "system/ISystem.h"

namespace OriGine {

/// <summary>
/// EntityReferenceListのEntityファイルを読み込むシステム
/// </summary>
class ResolveEntityReferences
    : public ISystem {
public:
    ResolveEntityReferences();
    ~ResolveEntityReferences() override = default;

    /// <summary>
    /// 初期化
    /// </summary>
    void Initialize() override;

    /// <summary>
    /// 終了処理
    /// </summary>
    void Finalize() override;

    /// <summary>
    /// EntityReferenceList を持つ全 Entity について、参照先の Entity ファイルを読み込む
    /// </summary>
    void Update() override;
};

} // namespace OriGine
