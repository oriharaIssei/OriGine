#include "EntityInspector.h"
#include "EntityInspectorCommands.h"

#ifdef ORIGINE_EDITOR_ENABLED

/// engine
#define RESOURCE_DIRECTORY
#include "editor/EditorConfig.h"
#include "math/MathEnv.h"
#include "EngineConfig.h"
#include "EngineInclude.h"

#include "scene/SceneFactory.h"
#include "scene/SceneJsonRegistry.h"

/// ECS
#include "component/renderer/primitive/BoxRenderer.h"
#include "component/transform/TransformComponents.h"
#include "system/SystemRunner.h"
#include "system/transform/TransformHierarchy.h"

// scene
#include "scene/SceneManager.h"

/// editor
#include "editor/EditorController.h"
#include "editor/sceneEditor/ComponentDescriptorDrawer.h"
#include "editor/sceneEditor/SceneEditor.h"
#include "editor/sceneEditor/SystemInspector.h"

/// externals
#include "myGui/MyGui.h"

using namespace OriGine;

namespace {

/// <summary>コンポーネント全体を JSON で入れ替えるコマンド。型を知らずに undo/redo するためのもの</summary>
class SetComponentJsonCommand
    : public IEditCommand {
public:
    SetComponentJsonCommand(Scene* _scene, const EntityHandle& _entity, ComponentTypeId _typeId, nlohmann::json _before, nlohmann::json _after)
        : scene_(_scene), entity_(_entity), typeId_(_typeId), before_(::std::move(_before)), after_(::std::move(_after)) {}

    void Execute() override { Apply(after_); }
    void Undo() override { Apply(before_); }

private:
    void Apply(const nlohmann::json& _value) {
        if (void* component = scene_->GetComponentRaw(entity_, typeId_)) {
            ComponentInfoRegistry::GetComponentInfo(typeId_).fromJson_(_value, component);
        }
    }

    Scene* scene_;
    EntityHandle entity_;
    ComponentTypeId typeId_;
    nlohmann::json before_;
    nlohmann::json after_;
};

/// <summary>
/// アプリ側で定義したコンポーネントの値を、保存に使う JSON の項目として編集する。
/// ImGui は OriGine.dll の中にあり、EXE 側の型に編集画面を書かせられないため
/// </summary>
void DrawAppComponentFields(Scene* _scene, const EntityHandle& _entity, const ComponentInfo& _info, const ::std::string& _idSuffix) {
    void* component = _scene->GetComponentRaw(_entity, _info.typeId_);
    if (!component) {
        return;
    }
    nlohmann::json value;
    _info.toJson_(component, value);
    if (!value.is_object()) {
        ::ImGui::TextDisabled("  (保存する値がありません)");
        return;
    }

    // ドラッグや入力を始める前の値。確定したときに、ここまで戻せるコマンドを積む
    static nlohmann::json valueBeforeEdit;
    for (const auto& [key, field] : value.items()) {
        const nlohmann::json before = value;
        const ::std::string label   = key + "##" + _idSuffix + "_" + key;
        bool changed                = false;
        if (field.is_boolean()) {
            bool v = field.get<bool>();
            if ((changed = ::ImGui::Checkbox(label.c_str(), &v))) {
                field = v;
            }
        } else if (field.is_number_integer()) {
            int v = field.get<int>();
            if ((changed = ::ImGui::DragInt(label.c_str(), &v))) {
                field = v;
            }
        } else if (field.is_number_float()) {
            float v = field.get<float>();
            if ((changed = ::ImGui::DragFloat(label.c_str(), &v, 0.01f))) {
                field = v;
            }
        } else if (field.is_string()) {
            ::std::string v = field.get<::std::string>();
            if ((changed = ::ImGui::InputText(label.c_str(), &v))) {
                field = v;
            }
        } else {
            // 配列や入れ子は表示だけ
            ::ImGui::TextDisabled("%s : %s", key.c_str(), field.dump().c_str());
            continue;
        }
        if (::ImGui::IsItemActivated()) {
            valueBeforeEdit = before;
        }
        if (changed) {
            _info.fromJson_(value, component);
        }
        if (::ImGui::IsItemDeactivatedAfterEdit()) {
            OriGine::EditorController::GetInstance()->PushCommand(
                ::std::make_unique<SetComponentJsonCommand>(_scene, _entity, _info.typeId_, valueBeforeEdit, value));
        }
    }
}

} // namespace

#pragma region "EntityInspector"

EntityInspectorArea::EntityInspectorArea(SceneEditorWindow* _window)
    : parentWindow_(_window), Editor::Area(nameof<EntityInspectorArea>()) {}
EntityInspectorArea::~EntityInspectorArea() {}
void EntityInspectorArea::Initialize() {
    AddRegion(::std::make_shared<EntityInformationRegion>(this));
    AddRegion(::std::make_shared<EntityComponentRegion>(this));
}
void EntityInspectorArea::Finalize() {
    for (auto& [name, region] : regions_) {
        region->Finalize();
        region.reset();
    }
    regions_.clear();
}

EntityInformationRegion::EntityInformationRegion(EntityInspectorArea* _parent)
    : Editor::Region(nameof(this)), parentArea_(_parent) {}
EntityInformationRegion::~EntityInformationRegion() {}
void EntityInformationRegion::Initialize() {}
void EntityInformationRegion::DrawGui() {
    auto currentScene             = parentArea_->GetParentWindow()->GetCurrentScene();
    EntityHandle editEntityHandle = parentArea_->GetEditEntityHandle();
    auto editEntity               = currentScene->GetEntityRepositoryRef()->GetEntity(editEntityHandle);

    ::ImGui::Text("Entity Information");
    if (!editEntity) {
        ::ImGui::Text("No entity selected.");
        return;
    }

    if (::ImGui::Button("Delete")) {
        auto deleteCommand = ::std::make_unique<DeleteEntityCommand>(parentArea_, editEntityHandle);
        OriGine::EditorController::GetInstance()->PushCommand(::std::move(deleteCommand));

        auto changeEditEntityCommand = ::std::make_unique<ChangeEditEntityCommand>(parentArea_, EntityHandle(), editEntityHandle);
        OriGine::EditorController::GetInstance()->PushCommand(::std::move(changeEditEntityCommand));
    }

    if (::ImGui::Button("SaveForFile")) {
        // templateに追加
        SceneJsonRegistry::GetInstance()->RegisterEntityTemplateFromEntity(editEntity->GetDataType(), currentScene, editEntity);
        // 追加したtemplateを保存
        SceneJsonRegistry::GetInstance()->SaveEntityTemplate(kApplicationResourceDirectory + '/' + kEntityTemplateFolder, editEntity->GetDataType());
    }

    ::ImGui::Spacing();
    ::ImGui::Separator();
    ::ImGui::Spacing();

    std::string handleStr = uuids::to_string(editEntityHandle.uuid);

    ::ImGui::Text("Entity Handle  : %s", handleStr.c_str());
    {
        ::std::string label = "EntityName##" + handleStr;
        ::ImGui::InputText(label.c_str(), &parentArea_->GetEditEntityNameRef());

        if (::ImGui::IsItemDeactivatedAfterEdit()) {
            auto command = ::std::make_unique<ChangeEntityNameCommand>(parentArea_, editEntityHandle, parentArea_->GetEditEntityName());
            OriGine::EditorController::GetInstance()->PushCommand(::std::move(command));
        }
    }

    bool isUnique = editEntity->IsUnique();
    if (::ImGui::Checkbox("Entity is Unique", &isUnique)) {
        auto command = ::std::make_unique<ChangeEntityUniquenessCommand>(parentArea_, editEntityHandle, editEntity->IsUnique());
        OriGine::EditorController::GetInstance()->PushCommand(::std::move(command));
    }

    if (::ImGui::IsItemHovered()) {
        ::ImGui::SetTooltip("Unique entities cannot be duplicated.");
    }

    bool ShouldSave = editEntity->ShouldSave();
    if (::ImGui::Checkbox("Should Save", &ShouldSave)) {
        auto command = ::std::make_unique<ChangeEntityShouldSaveCommand>(parentArea_, editEntityHandle, !ShouldSave /*変更前に戻す*/);
        OriGine::EditorController::GetInstance()->PushCommand(::std::move(command));
    }

    // 座標の親。姿勢を持つ Entity 同士でだけ選べる
    const EntityRepository* entities    = currentScene->GetEntityRepository();
    const TransformHierarchy* hierarchy = currentScene->GetTransformHierarchy();
    const EntityRef editRef             = entities->GetRef(editEntityHandle);
    if (hierarchy->HasPose(editRef)) {
        const EntityRef parent       = hierarchy->GetParent(editRef);
        const ::std::string preview  = parent.IsValid() ? entities->GetEntities()[parent.index_].GetUniqueID() : "(none)";
        const ::std::string comboTag = "Parent##" + handleStr;
        if (::ImGui::BeginCombo(comboTag.c_str(), preview.c_str())) {
            // 走査中は Chunk を動かせないが、コマンドは積まれるだけで実行は後なので問題ない
            const auto select = [&](const EntityHandle& _newParent) {
                OriGine::EditorController::GetInstance()->PushCommand(::std::make_unique<ChangeParentCommand>(parentArea_, editEntityHandle, _newParent));
            };
            if (::ImGui::Selectable("(none)", !parent.IsValid()) && parent.IsValid()) {
                select(EntityHandle());
            }
            currentScene->ForEachComponent<Matrix>([&](const EntityHandle& _handle, Matrix&) {
                const EntityRef candidate = entities->GetRef(_handle);
                if (!hierarchy->HasPose(candidate)) {
                    return;
                }
                // 自分と自分の子孫を親にすると循環するので、候補に出さない
                for (EntityRef ancestor = candidate; ancestor.IsValid(); ancestor = hierarchy->GetParent(ancestor)) {
                    if (ancestor == editRef) {
                        return;
                    }
                }
                const bool selected = candidate == parent;
                if (::ImGui::Selectable(entities->GetEntities()[candidate.index_].GetUniqueID().c_str(), selected) && !selected) {
                    select(_handle);
                }
            });
            ::ImGui::EndCombo();
        }
    }
}
void EntityInformationRegion::Finalize() {}

EntityComponentRegion::EntityComponentRegion(EntityInspectorArea* _parent)
    : Editor::Region(nameof<EntityComponentRegion>()), parentArea_(_parent) {}
EntityComponentRegion::~EntityComponentRegion() {}
void EntityComponentRegion::Initialize() {}
void EntityComponentRegion::DrawGui() {
    auto currentScene             = parentArea_->GetParentWindow()->GetCurrentScene();
    EntityHandle editEntityHandle = parentArea_->GetEditEntityHandle();
    auto editEntity               = currentScene->GetEntity(editEntityHandle);

    ::ImGui::SeparatorText("Entity Components");
    ::ImGui::Spacing();

    if (!editEntity) {
        return;
    }
    ::ImGui::Indent();

    if (::ImGui::Button("+ Add Component")) {
        auto selectAddComponentArea = parentArea_->GetParentWindow()->GetAreas().find("SelectAddComponentArea")->second.get();
        if (selectAddComponentArea) {
            auto selectArea = dynamic_cast<SelectAddComponentArea*>(selectAddComponentArea);
            if (selectArea) {
                selectArea->SetTargets({editEntityHandle});
                selectArea->SetOpen(true);
            } else {
                LOG_ERROR("Failed to cast SelectAddComponentArea.");
            }
        } else {
            LOG_ERROR("SelectAddComponentArea not found in parent window.");
        }
    }

    ::ImGui::Spacing();

    // 型を知らずに、このエンティティの Archetype の mask(型ID の集合)を辿り、実際に持つ型だけ描く。
    // エディタ専用の低頻度パス(1フレームに1回、エンティティ選択中のみ)。
    ComponentRegistry* registry = ComponentRegistry::GetInstance();
    const ComponentMask mask    = currentScene->GetComponentMask(editEntityHandle);

    // 4型が揃っていれば先頭に「Transform」1つで出す。欠けている時は持っている型をそのまま出す
    if (eulerOwner_ != editEntityHandle) {
        eulerOwner_ = EntityHandle();
    }
    const bool hasTransform = (mask & PoseComponentMask()) == PoseComponentMask();
    if (hasTransform) {
        DrawTransform(currentScene, editEntityHandle, editEntity->GetUniqueID());
    }

    for (uint32_t typeId = 0; typeId < kMaxComponentTypes; ++typeId) {
        if (!mask.test(typeId) || (hasTransform && PoseComponentMask().test(typeId))) {
            continue;
        }

        const std::string& typeName = registry->GetTypeName(typeId);

        if (!::ImGui::CollapsingHeader(typeName.c_str())) {
            continue;
        }
        ::ImGui::Indent();

        // この型のディスクリプタは1回だけ引けばよい(同じ型の複数インデックスで共通)。
        const TypeDesc* desc = GetTypeDescriptor(typeId);
        if (desc && ::std::string(desc->typeName_) != typeName) {
            // ここに来るのは ComponentRegistry の型名<->型ID対応と生成コードが登録した typeId_ が
            // ずれている場合だけ(通常はあり得ない)。オフセット経由の書き込みは型の取り違えが
            // 即クラッシュに繋がるため、疑わしい場合は編集経路ごと止める(書き込まない)。
            LOG_ERROR("EntityComponentRegion: 型ID {} のディスクリプタ名 '{}' が ComponentRegistry の型名 '{}' と一致しません。編集を無効化します。",
                typeId, desc->typeName_, typeName);
            desc = nullptr;
        }

        // 1 Entity につき同じ型は1個になったので、旧実装の「同じ型の複数インデックス」のループは無い
        {
            const ::std::string& instanceLabel = typeName;

            if (::ImGui::Button(::std::string("X##" + instanceLabel + editEntity->GetUniqueID()).c_str())) {
                auto removeCommand = ::std::make_unique<RemoveComponentFromEditListCommand>(parentArea_, ::std::vector<::std::string>{typeName});
                OriGine::EditorController::GetInstance()->PushCommand(::std::move(removeCommand));
            } else {
                ::ImGui::SameLine();
                ::ImGui::Text("%s", instanceLabel.c_str());

                if (typeId == GetComponentTypeId<BoxRenderer>()) {
                    // 型ディスクリプタが無い型は値を編集できないので、BoxRenderer は自前の編集 UI を呼ぶ
                    if (BoxRenderer* box = currentScene->GetComponent<BoxRenderer>(editEntityHandle)) {
                        box->Edit(currentScene, editEntityHandle, editEntity->GetUniqueID() + "_" + instanceLabel);
                    }
                } else if (const ComponentInfo& info = ComponentInfoRegistry::GetComponentInfo(typeId); !desc && info.isAppType_ && info.toJson_ && info.fromJson_) {
                    ::ImGui::Indent();
                    DrawAppComponentFields(currentScene, editEntityHandle, info, editEntity->GetUniqueID() + "_" + instanceLabel);
                    ::ImGui::Unindent();
                } else if (!desc) {
                    // 10型(tools/ReflectionCodeGen/targets.txt)以外は未登録。黙って何も出さないのが
                    // 一番悪いので、削除以外は編集できないことを明示する。
                    ::ImGui::TextDisabled("  (型ディスクリプタが未登録のため値は編集できません)");
                } else if (void* comp = currentScene->GetComponentRaw(editEntityHandle, typeId)) {
                    ::ImGui::Indent();
                    DrawComponentFieldsViaDescriptor(comp, *desc, editEntity->GetUniqueID() + "_" + instanceLabel);
                    ::ImGui::Unindent();
                }
            }
        }

        ::ImGui::Unindent();
    }

    ::ImGui::Unindent();
}
void EntityComponentRegion::Finalize() {}

void EntityComponentRegion::DrawTransform(Scene* _scene, const EntityHandle& _handle, const ::std::string& _idSuffix) {
    if (!::ImGui::CollapsingHeader("Transform##Pose")) {
        return;
    }
    ::ImGui::Indent();

    if (::ImGui::Button(("X##Transform" + _idSuffix).c_str())) {
        ::std::vector<::std::string> typeNames;
        for (ComponentTypeId typeId = 0; typeId < kMaxComponentTypes; ++typeId) {
            if (PoseComponentMask().test(typeId)) {
                typeNames.push_back(ComponentRegistry::GetInstance()->GetTypeName(typeId));
            }
        }
        OriGine::EditorController::GetInstance()->PushCommand(::std::make_unique<RemoveComponentFromEditListCommand>(parentArea_, typeNames));
    } else {
        // ワールド行列は TransformSystem が毎フレーム作り直すので、編集の後処理は要らない
        DragGuiVectorCommand<3, float>("Position##Transform" + _idSuffix, _scene->GetComponent<Translate>(_handle)->value, 0.01f);

        Quaternion& rotate       = _scene->GetComponent<Rotate>(_handle)->value;
        const Quaternion cached  = Quaternion::FromEulerAngles(eulerDegrees_ * kDeg2Rad);
        const Quaternion current = Quaternion::Normalize(rotate);
        // q と -q は同じ回転。正規化の誤差は許し、undo や他からの変更なら角度を求め直す
        float plus = 0.f, minus = 0.f;
        for (int i = 0; i < 4; ++i) {
            plus  = (::std::max)(plus, ::std::fabs(cached[i] - current[i]));
            minus = (::std::max)(minus, ::std::fabs(cached[i] + current[i]));
        }
        if (eulerOwner_ != _handle || (::std::min)(plus, minus) > 1.0e-5f) {
            eulerOwner_   = _handle;
            eulerDegrees_ = current.ToEulerAngles() * kRad2Deg;
        }
        const ::std::string rotationLabel = "Rotation##Transform" + _idSuffix;
        static GuiValuePool<Quaternion> rotationPool;
        CommandOnEditEnd(rotationPool, rotationLabel, rotate, ::std::function<void(Quaternion*)>(), [&] {
            if (!DragVectorGui(rotationLabel, eulerDegrees_, 0.5f)) {
                return false;
            }
            rotate = Quaternion::FromEulerAngles(eulerDegrees_ * kDeg2Rad);
            return true;
        });

        DragGuiVectorCommand<3, float>("Scale##Transform" + _idSuffix, _scene->GetComponent<Scale>(_handle)->value, 0.01f);

        if (::ImGui::TreeNode("Matrix##Transform")) {
            // 計算結果なので読むだけ
            const Matrix4x4& world = _scene->GetComponent<Matrix>(_handle)->value;
            for (int row = 0; row < 4; ++row) {
                ::ImGui::Text("%8.3f %8.3f %8.3f %8.3f", world[row][0], world[row][1], world[row][2], world[row][3]);
            }
            ::ImGui::TreePop();
        }
    }
    ::ImGui::Unindent();
}

::std::string DrawComponentTypeRows(const ::std::string& _search, const ::std::vector<::std::string>& _selected) {
    const auto matches    = [&](::std::string_view _name) { return _name.find(_search) != ::std::string_view::npos; };
    ComponentRegistry* registry = ComponentRegistry::GetInstance();
    const ::std::string& transformName = registry->GetTypeName(GetComponentTypeId<Translate>());

    ::std::string clicked;
    const auto row = [&](const char* _label, const ::std::string& _typeName) {
        const bool isSelected = ::std::find(_selected.begin(), _selected.end(), _typeName) != _selected.end();
        if (::ImGui::Selectable(_label, isSelected)) {
            clicked = _typeName;
        }
    };
    if (matches("Transform") || matches("Scale") || matches("Rotate") || matches("Translate") || matches("Matrix")) {
        row("Transform", transformName);
    }
    for (const ::std::string& name : registry->GetComponentTypeNames()) {
        const ComponentTypeId typeId = registry->FindTypeId(name);
        if (!PoseComponentMask().test(typeId) && typeId != GetComponentTypeId<Parent>() && matches(name)) {
            row(name.c_str(), name);
        }
    }
    return clicked;
}

SelectAddComponentArea::SelectAddComponentArea(SceneEditorWindow* _parentWindow)
    : Editor::Area(nameof(this)), parentWindow_(_parentWindow) {
    isOpen_.Set(false);
    isFocused_.Set(false);
}
SelectAddComponentArea::~SelectAddComponentArea() {}

void SelectAddComponentArea::Initialize() {
    AddRegion(::std::make_shared<ComponentListRegion>(this));
    // 初期化時にコンポーネントのタイプ名をクリア
    componentTypeNames_.clear();
    targetEntityHandles_.clear();
}

void SelectAddComponentArea::DrawGui() {
    bool isOpen = isOpen_.Current();

    if (!isOpen) {
        isOpen_.Set(isOpen);
        isFocused_.Set(::ImGui::IsWindowFocused());
        UpdateFocusAndOpenState();
        return;
    }

    if (::ImGui::Begin(name_.c_str(), &isOpen)) {
        if (!::ImGui::IsWindowFocused()) {
            ::ImGui::SetWindowFocus(); // このウィンドウを最前面に
        }

        areaSize_ = ::ImGui::GetWindowSize();

        for (auto& [name, region] : regions_) {
            if (region) {
                ::ImGui::BeginGroup();
                region->DrawGui();
                ::ImGui::EndGroup();
            }
        }
    }

    // OK / CANCEL は中の Region が isOpen_ を false にする。控えの isOpen はそれを知らないので、
    // ここで書くと開いたままに戻る。まだ開いているときだけ × の結果を反映する
    if (isOpen_.Current()) {
        isOpen_.Set(isOpen);
    }
    isFocused_.Set(::ImGui::IsWindowFocused());
    UpdateFocusAndOpenState();

    ::ImGui::End();
}

void SelectAddComponentArea::Finalize() {
    Editor::Area::Finalize();
    componentTypeNames_.clear(); // コンポーネントのタイプ名をクリア
    targetEntityHandles_.clear(); // 対象のエンティティIDリストをクリア
}

void SelectAddComponentArea::SetTargets(const ::std::list<EntityHandle>& _targets) {
    targetEntityHandles_ = _targets;
}

SelectAddComponentArea::ComponentListRegion::ComponentListRegion(SelectAddComponentArea* _parentArea) : Editor::Region(nameof(this)), parentArea_(_parentArea) {}
SelectAddComponentArea::ComponentListRegion::~ComponentListRegion() {}

void SelectAddComponentArea::ComponentListRegion::Initialize() {
}

void SelectAddComponentArea::ComponentListRegion::DrawGui() {
    ::std::string label = "Search##SelectAddComponent";

    ::ImGui::InputText(label.c_str(), &searchBuff_[0], sizeof(char) * 256);
    searchBuff_ = ::std::string(searchBuff_.c_str());

    float parentHeight = ::ImGui::GetWindowHeight();
    float itemHeight   = ::ImGui::GetItemRectSize().y * 2.f; // 直前のアイテムの高さ
    float padding      = ::ImGui::GetStyle().WindowPadding.y * 6.f;

    // 必要に応じてパディングを2倍（上下分）にする場合も
    float childHeight = parentHeight - (itemHeight + padding);

    ::ImGui::BeginChild(
        "ComponentList",
        ImVec2(0, childHeight),
        ImGuiChildFlags_Border);

    // ImGuiのスタイルで選択色を設定（必要に応じてアプリ全体で設定してもOK）
    const auto& c         = EditorConfig::Color::kWinSelectColor;
    ImVec4 winSelectColor = ImVec4(c[R], c[G], c[B], c[A]); // Windows風の青
    ::ImGui::PushStyleColor(ImGuiCol_Header, winSelectColor);
    ::ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(c[R], c[G], c[B], EditorConfig::Color::kWinSelectHeaderAlpha));
    ::ImGui::PushStyleColor(ImGuiCol_HeaderActive, winSelectColor);
    if (const ::std::string name = DrawComponentTypeRows(searchBuff_, parentArea_->componentTypeNames_); !name.empty()) {
        // 選択状態か判定
        bool isSelected = ::std::find(parentArea_->componentTypeNames_.begin(), parentArea_->componentTypeNames_.end(), name) != parentArea_->componentTypeNames_.end();

        if (!isSelected) {
            if (!::ImGui::GetIO().KeyShift) {
                auto clearCommand = ::std::make_unique<ClearComponentTypeNamesCommand>(parentArea_);
                OriGine::EditorController::GetInstance()->PushCommand(::std::move(clearCommand));
            }
            // まだ選択されていなければ追加
            auto command = ::std::make_unique<AddComponentTypeNamesCommand>(parentArea_, name);
            OriGine::EditorController::GetInstance()->PushCommand(::std::move(command));
        } else {
            // すでに選択されていれば解除
            auto command = ::std::make_unique<RemoveComponentTypeNamesCommand>(parentArea_, name);
            OriGine::EditorController::GetInstance()->PushCommand(::std::move(command));
        }
    }

    ::ImGui::PopStyleColor(3); // スタイルのポップ

    ::ImGui::EndChild();

    ::ImGui::Spacing();

    // 無効な OK を Selectable にすると当たり判定が行の右端まで広がり、同じ行の CANCEL が押せなくなる
    ::ImGui::BeginDisabled(parentArea_->componentTypeNames_.empty());
    if (::ImGui::Button("OK")) {
        // OKボタンが押された場合、選択されたコンポーネントを追加
        for (auto& compTypeName : parentArea_->componentTypeNames_) {
            auto addCompCommand = ::std::make_unique<AddComponentCommand>(parentArea_->targetEntityHandles_, compTypeName);
            OriGine::EditorController::GetInstance()->PushCommand(::std::move(addCompCommand));
        }

        auto clearEntitiesCommand = ::std::make_unique<ClearComponentTargetEntitiesCommand>(parentArea_);
        OriGine::EditorController::GetInstance()->PushCommand(::std::move(clearEntitiesCommand));

        auto clearComponentNamesCommand = ::std::make_unique<ClearComponentTypeNamesCommand>(parentArea_);
        OriGine::EditorController::GetInstance()->PushCommand(::std::move(clearComponentNamesCommand));

        parentArea_->isOpen_.Set(false); // エリアを閉じる
        parentArea_->isFocused_.Set(false); // フォーカスを外す
    }
    ::ImGui::EndDisabled();

    ::ImGui::SameLine();

    if (::ImGui::Button("CANCEL")) {
        // キャンセルボタンが押された場合、選択をクリア
        auto clearEntitiesCommand = ::std::make_unique<ClearComponentTargetEntitiesCommand>(parentArea_);
        OriGine::EditorController::GetInstance()->PushCommand(::std::move(clearEntitiesCommand));

        auto clearComponentNamesCommand = ::std::make_unique<ClearComponentTypeNamesCommand>(parentArea_);
        OriGine::EditorController::GetInstance()->PushCommand(::std::move(clearComponentNamesCommand));

        parentArea_->isOpen_.Set(false); // エリアを閉じる
        parentArea_->isFocused_.Set(false); // フォーカスを外す
    }
}

void SelectAddComponentArea::ComponentListRegion::Finalize() {}

#pragma endregion

void SelectAddComponentArea::RemoveComponentTypeName(const ::std::string& _name) {
    auto& names = componentTypeNames_;
    auto it     = ::std::remove(names.begin(), names.end(), _name);
    if (it != names.end()) {
        names.erase(it, names.end());
    }
}

#endif // _DEBUG
