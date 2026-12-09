#include "OutlineComponent.h"

/// engine
#include "Engine.h"
#include "scene/Scene.h"

/// ECS
// component
#include "component/material/Material.h"

#include "component/renderer/MeshRenderer.h"
#include "component/renderer/ModelMeshRenderer.h"
#include "component/renderer/primitive/BoxRenderer.h"
#include "component/renderer/primitive/CylinderRenderer.h"
#include "component/renderer/primitive/PlaneRenderer.h"
#include "component/renderer/primitive/RingRenderer.h"
#include "component/renderer/primitive/SphereRenderer.h"

#ifdef ORIGINE_EDITOR_ENABLED
#include "myGui/MyGui.h"
#include "editor/EditorController.h"
#include <format>
#endif // DEBUG

using namespace OriGine;

OutlineComponent::OutlineComponent() {}
OutlineComponent::~OutlineComponent() {}

/// <summary>
/// アウトライン色・太さを渡すための定数バッファを GPU 上に確保する
/// </summary>
void OutlineComponent::Initialize(Scene* /*_scene*/, const EntityHandle& /*_owner*/) {
    paramData.CreateBuffer(Engine::GetInstance()->GetDxDevice()->device_);
}

void OutlineComponent::Finalize() {
    paramData.Finalize();
}

void OutlineComponent::Edit([[maybe_unused]] Scene* _scene, [[maybe_unused]] const EntityHandle& _owner, [[maybe_unused]] const std::string& _parentLabel) {
#ifdef ORIGINE_EDITOR_ENABLED
    CheckBoxCommand("Is Active##" + _parentLabel, isActive);

    ImGui::Spacing();

    ColorEditGui("Outline Color##" + _parentLabel, paramData.openData_.outlineColor);

    ImGui::Spacing();

    DragGuiCommand("Outline Width##" + _parentLabel, paramData.openData_.outlineWidth, 0.01f);

    ImGui::Spacing();

    // material
    // usingMaterialHandle は「Material を持つ Entity」のハンドル。ModelMeshRenderer を持つ Entity では
    // メッシュごとの子 Entity が候補になるので、メッシュ番号で選ぶ(旧: 同じ Entity の Material 配列から選ぶ)。
    // 未設定なら所有 Entity の Material を使う(描画側のフォールバックは変えていない)
    if (auto* modelRenderer = _scene->GetComponent<ModelMeshRenderer>(_owner)) {
        const std::string comboLabel = "Material Mesh##" + _parentLabel;
        const std::string preview    = usingMaterialHandle.IsValid() ? uuids::to_string(usingMaterialHandle.uuid) : std::string("(owner's Material)");
        if (ImGui::BeginCombo(comboLabel.c_str(), preview.c_str())) {
            if (ImGui::Selectable("(owner's Material)", !usingMaterialHandle.IsValid())) {
                OriGine::EditorController::GetInstance()->PushCommand(
                    std::make_unique<SetterCommand<EntityHandle>>(&usingMaterialHandle, EntityHandle{}));
            }
            for (int32_t i = 0; i < modelRenderer->GetMaterialHandleCount(); ++i) {
                const EntityHandle candidate = modelRenderer->GetMaterialHandle(i);
                if (!candidate.IsValid() || !modelRenderer->FindMaterial(_scene, i)) {
                    continue;
                }
                const std::string itemLabel = std::format("Mesh [{}] : {}##{}", i, uuids::to_string(candidate.uuid), _parentLabel);
                if (ImGui::Selectable(itemLabel.c_str(), usingMaterialHandle == candidate)) {
                    OriGine::EditorController::GetInstance()->PushCommand(
                        std::make_unique<SetterCommand<EntityHandle>>(&usingMaterialHandle, candidate));
                }
            }
            ImGui::EndCombo();
        }
    }
    if (usingMaterialHandle.IsValid() && _scene->GetComponent<Material>(usingMaterialHandle)) {
        ImGui::Text("Using Material Entity: %s", uuids::to_string(usingMaterialHandle.uuid).c_str());
    } else if (_scene->GetComponent<Material>(_owner)) {
        ImGui::Text("Using Material: owner's Material (default)");
    } else {
        ImGui::Text("Material is not assigned!");
    }

#endif // DEBUG
}

/// <summary>
/// OutlineComponent を JSON へ書き出す
/// </summary>
void OriGine::to_json(nlohmann::json& _j, const OutlineComponent& _comp) {
    _j["isActive"]            = _comp.isActive;
    // 旧 ComponentHandle の保存形式(uuid 文字列)を保つ。EntityHandle 既定の {"uuid": ...} にするとセーブデータ・golden が変わる
    _j["usingMaterialHandle"] = uuids::to_string(_comp.usingMaterialHandle.uuid);
    _j["outlineWidth"]        = _comp.paramData.openData_.outlineWidth;
    _j["outlineColor"]        = _comp.paramData.openData_.outlineColor;
}

/// <summary>
/// JSON から OutlineComponent を復元する
/// </summary>
void OriGine::from_json(const nlohmann::json& _j, OutlineComponent& _comp) {
    _j.at("isActive").get_to(_comp.isActive);
    {
        // 文字列(現形式)とオブジェクト {"uuid": ...}(EntityHandle 既定形式)の両方を受ける
        const nlohmann::json& h = _j.at("usingMaterialHandle");
        std::string uuidStr     = h.is_object() ? h.at("uuid").get<std::string>() : h.get<std::string>();
        auto uuid               = uuids::uuid::from_string(uuidStr);
        if (uuid.has_value()) {
            _comp.usingMaterialHandle.uuid = uuid.value();
        }
    }
    _j.at("outlineWidth").get_to(_comp.paramData.openData_.outlineWidth);
    _j.at("outlineColor").get_to(_comp.paramData.openData_.outlineColor);
}
