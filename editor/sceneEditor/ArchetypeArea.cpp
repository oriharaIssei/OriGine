#include "ArchetypeArea.h"

#ifdef ORIGINE_EDITOR_ENABLED

/// stl
#include <algorithm>

/// ECS
#include "component/ComponentRegistry.h"
#include "component/transform/TransformComponents.h"
#include "scene/ArchetypeAsset.h"

/// editor
#include "editor/sceneEditor/EntityInspector.h"

/// externals
#include "myGui/MyGui.h"

using namespace OriGine;

ArchetypeEditorArea::ArchetypeEditorArea(SceneEditorWindow*)
    : Editor::Area(nameof<ArchetypeEditorArea>()) {}

void ArchetypeEditorArea::Initialize() {
    isOpen_.Set(false);
    isFocused_.Set(false);
}

void ArchetypeEditorArea::Open() {
    saved_       = ArchetypeAsset::ListNames();
    confirmName_.clear();
    status_.clear();
    isOpen_.Set(true);
}

void ArchetypeEditorArea::DrawGui() {
    bool isOpen = isOpen_.Current();
    if (!isOpen) {
        isOpen_.Set(isOpen);
        isFocused_.Set(false);
        UpdateFocusAndOpenState();
        return;
    }

    if (::ImGui::Begin(name_.c_str(), &isOpen)) {
        ::ImGui::InputText("Name##ArcheType", &archetypeName_);
        ::ImGui::InputText("Search##ArcheType", &search_);

        ::ImGui::BeginChild("ArcheTypeComponents", ImVec2(0, 260), ImGuiChildFlags_Border);
        if (const ::std::string clicked = DrawComponentTypeRows(search_, selected_); !clicked.empty()) {
            // 複数選べるように、クリックのたびに入れたり外したりする
            if (::std::erase(selected_, clicked) == 0) {
                selected_.push_back(clicked);
            }
        }
        ::ImGui::EndChild();

        if (::ImGui::Button("Save##ArcheType")) {
            Save();
        }
        if (!confirmName_.empty() && confirmName_ == archetypeName_) {
            ::ImGui::Text("'%s' は既にあります。上書きしますか?", confirmName_.c_str());
            if (::ImGui::Button("Overwrite##ArcheType")) {
                loadedName_ = archetypeName_;
                Save();
            }
            ::ImGui::SameLine();
            if (::ImGui::Button("Cancel##ArcheType")) {
                confirmName_.clear();
            }
        }
        ::ImGui::TextUnformatted(status_.c_str());

        ::ImGui::SeparatorText("Saved");
        for (const ::std::string& name : saved_) {
            if (::ImGui::Selectable((name + "##SavedArcheType").c_str(), name == loadedName_)) {
                Load(name);
                break;
            }
        }
    }
    if (isOpen_.Current()) {
        isOpen_.Set(isOpen);
    }
    isFocused_.Set(::ImGui::IsWindowFocused());
    UpdateFocusAndOpenState();
    ::ImGui::End();
}

void ArchetypeEditorArea::Save() {
    confirmName_.clear();
    if (!ArchetypeAsset::IsValidName(archetypeName_)) {
        status_ = "この名前は使えません";
    } else if (selected_.empty()) {
        status_ = "型を選んでください";
    } else if (archetypeName_ != loadedName_ && ArchetypeAsset::Exists(archetypeName_)) {
        confirmName_ = archetypeName_;
        status_.clear();
    } else if (ArchetypeAsset::Save(archetypeName_, selected_)) {
        loadedName_ = archetypeName_;
        saved_      = ArchetypeAsset::ListNames();
        status_     = "保存しました";
    } else {
        status_ = "保存できませんでした";
    }
}

void ArchetypeEditorArea::Load(const ::std::string& _name) {
    const ComponentMask mask = ArchetypeAsset::Load(_name);
    if (mask.none()) {
        status_ = "読み込めませんでした";
        return;
    }
    selected_.clear();
    const ComponentTypeId representative = GetComponentTypeId<Translate>();
    for (ComponentTypeId typeId = 0; typeId < kMaxComponentTypes; ++typeId) {
        if (mask.test(typeId) && (typeId == representative || !PoseComponentMask().test(typeId))) {
            selected_.push_back(ComponentRegistry::GetInstance()->GetTypeName(typeId));
        }
    }
    archetypeName_       = _name;
    loadedName_ = _name;
    confirmName_.clear();
    status_.clear();
}

#endif // ORIGINE_EDITOR_ENABLED
