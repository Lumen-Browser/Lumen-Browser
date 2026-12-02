// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_spaces_bar_view.h"

#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/kestrel_shell/lumen_space_editor_bubble.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_service.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_types.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_tracker.h"

namespace lumen {

namespace {

constexpr int kMenuCmdEditSpace = 1;
constexpr int kMenuCmdDeleteSpace = 2;

constexpr int kPillBaseSwitchCmd = 100;
constexpr int kPillCmdNewSpace = 1;
constexpr int kPillCmdEditCurrent = 2;

class SpaceContextMenuDelegate : public ui::SimpleMenuModel::Delegate {
 public:
  SpaceContextMenuDelegate(LumenSpacesCoordinator* coordinator,
                           views::View* anchor_view,
                           std::string space_id)
      : coordinator_(coordinator),
        anchor_view_(anchor_view),
        space_id_(std::move(space_id)) {}

  bool IsCommandIdChecked(int command_id) const override { return false; }
  bool IsCommandIdEnabled(int command_id) const override {
    if (command_id == kMenuCmdDeleteSpace) {
      return coordinator_ && coordinator_->service() &&
             coordinator_->service()->spaces().size() > 1;
    }
    return true;
  }
  void ExecuteCommand(int command_id, int event_flags) override {
    if (!coordinator_) {
      return;
    }
    if (command_id == kMenuCmdEditSpace) {
      auto tracker = std::make_unique<views::ViewTracker>(anchor_view_);
      coordinator_->AuthenticateForSpaceAction(
          space_id_,
          base::BindOnce(
              [](std::unique_ptr<views::ViewTracker> anchor_tracker,
                 LumenSpacesCoordinator* coordinator, std::string space_id) {
                if (anchor_tracker && anchor_tracker->view() && coordinator) {
                  LumenSpaceEditorBubble::Show(anchor_tracker->view(),
                                               views::BubbleBorder::BOTTOM_LEFT,
                                               coordinator, space_id);
                }
              },
              std::move(tracker), base::Unretained(coordinator_.get()),
              space_id_));
    } else if (command_id == kMenuCmdDeleteSpace) {
      coordinator_->DeleteSpace(space_id_);
    }
  }

 private:
  raw_ptr<LumenSpacesCoordinator> coordinator_;
  raw_ptr<views::View> anchor_view_;
  std::string space_id_;
};

class SpacePillButton : public views::LabelButton,
                        public views::ContextMenuController {
  METADATA_HEADER(SpacePillButton, views::LabelButton)

 public:
  SpacePillButton(const LumenSpace& space,
                  bool is_active,
                  base::RepeatingClosure on_press,
                  base::RepeatingCallback<void(views::View*,
                                               const gfx::Point&,
                                               ui::mojom::MenuSourceType)>
                      on_context_menu)
      : views::LabelButton(
            std::move(on_press),
            !space.emoji.empty()
                ? space.emoji
                : (!space.name.empty() ? space.name.substr(0, 1) : u"•")),
        on_context_menu_(std::move(on_context_menu)) {
    SetMinSize(gfx::Size(28, 28));
    SetMaxSize(gfx::Size(28, 28));
    SetHorizontalAlignment(gfx::ALIGN_CENTER);
    label()->SetSubpixelRenderingEnabled(false);

    const std::u16string tab_count =
        base::NumberToString16(space.tabs.size()) +
        (space.tabs.size() == 1 ? u" tab" : u" tabs");
    SetTooltipText(space.name + u" (" + tab_count + u")");
    SetAccessibleName(space.name);

    if (is_active) {
      SkColor tint = space.theme.seed_color.value_or(
          SkColorSetA(SK_ColorWHITE, 46));
      if (space.theme.seed_color.has_value()) {
        tint = SkColorSetA(*space.theme.seed_color, 90);
      }
      SetBackground(views::CreateRoundedRectBackground(tint, 8));
      SetBorder(views::CreateRoundedRectBorder(
          1, 8, SkColorSetA(SK_ColorWHITE, 80)));
    } else {
      SetBackground(views::CreateRoundedRectBackground(
          SkColorSetA(SK_ColorWHITE, 12), 8));
    }
    SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 2, 0, 2));
    set_context_menu_controller(this);
  }

  ~SpacePillButton() override = default;

  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override {
    if (on_context_menu_) {
      on_context_menu_.Run(source, point, source_type);
    }
  }

 private:
  base::RepeatingCallback<
      void(views::View*, const gfx::Point&, ui::mojom::MenuSourceType)>
      on_context_menu_;
};

BEGIN_METADATA(SpacePillButton)
END_METADATA

class PillDropdownMenuDelegate : public ui::SimpleMenuModel::Delegate {
 public:
  PillDropdownMenuDelegate(LumenSpacesCoordinator* coordinator,
                           views::View* anchor_view,
                           std::vector<std::string> space_ids)
      : coordinator_(coordinator),
        anchor_view_(anchor_view),
        space_ids_(std::move(space_ids)) {}

  bool IsCommandIdChecked(int command_id) const override {
    if (!coordinator_) {
      return false;
    }
    int idx = command_id - kPillBaseSwitchCmd;
    if (idx >= 0 && static_cast<size_t>(idx) < space_ids_.size()) {
      return space_ids_[idx] == coordinator_->active_space_id();
    }
    return false;
  }

  bool IsCommandIdEnabled(int command_id) const override { return true; }

  void ExecuteCommand(int command_id, int event_flags) override {
    if (!coordinator_) {
      return;
    }
    if (command_id == kPillCmdNewSpace) {
      LumenSpaceEditorBubble::Show(anchor_view_,
                                   views::BubbleBorder::TOP_LEFT,
                                   coordinator_, std::nullopt);
      return;
    }
    if (command_id == kPillCmdEditCurrent) {
      const std::string active_id = coordinator_->active_space_id();
      auto tracker = std::make_unique<views::ViewTracker>(anchor_view_);
      coordinator_->AuthenticateForSpaceAction(
          active_id,
          base::BindOnce(
              [](std::unique_ptr<views::ViewTracker> anchor_tracker,
                 LumenSpacesCoordinator* coordinator, std::string space_id) {
                if (anchor_tracker && anchor_tracker->view() && coordinator) {
                  LumenSpaceEditorBubble::Show(anchor_tracker->view(),
                                               views::BubbleBorder::TOP_LEFT,
                                               coordinator, space_id);
                }
              },
              std::move(tracker), base::Unretained(coordinator_.get()),
              active_id));
      return;
    }
    int idx = command_id - kPillBaseSwitchCmd;
    if (idx >= 0 && static_cast<size_t>(idx) < space_ids_.size()) {
      coordinator_->SwitchToSpace(space_ids_[idx]);
    }
  }

 private:
  raw_ptr<LumenSpacesCoordinator> coordinator_;
  raw_ptr<views::View> anchor_view_;
  std::vector<std::string> space_ids_;
};

}  // namespace

// -----------------------------------------------------------------------------
// LumenSpacesBarView
// -----------------------------------------------------------------------------

LumenSpacesBarView::LumenSpacesBarView(BrowserWindowInterface* browser)
    : browser_(browser),
      coordinator_(LumenSpacesCoordinator::From(browser)) {
  SetOrientation(views::LayoutOrientation::kHorizontal);
  SetMainAxisAlignment(views::LayoutAlignment::kCenter);
  SetCrossAxisAlignment(views::LayoutAlignment::kCenter);
  SetCollapseMargins(false);

  if (coordinator_) {
    coordinator_observation_.Observe(coordinator_);
  }
  RebuildButtons();
}

LumenSpacesBarView::~LumenSpacesBarView() = default;

void LumenSpacesBarView::SetCompactMode(bool compact) {
  if (compact_mode_ == compact) {
    return;
  }
  compact_mode_ = compact;
  RebuildButtons();
}

void LumenSpacesBarView::OnActiveSpaceChanged(const LumenSpace& space) {
  RebuildButtons();
}

void LumenSpacesBarView::OnSpacesListChanged() {
  RebuildButtons();
}

void LumenSpacesBarView::RebuildButtons() {
  RemoveAllChildViews();
  add_button_ = nullptr;

  if (!coordinator_ || !coordinator_->service()) {
    SetVisible(false);
    return;
  }
  SetVisible(true);

  const auto& spaces = coordinator_->service()->spaces();
  const std::string& active_id = coordinator_->active_space_id();

  for (const LumenSpace& space : spaces) {
    const bool is_active = (space.id == active_id);
    if (compact_mode_ && !is_active) {
      continue;
    }
    auto btn = std::make_unique<SpacePillButton>(
        space, is_active,
        base::BindRepeating(
            [](LumenSpacesCoordinator* coordinator, std::string id) {
              if (coordinator) {
                coordinator->SwitchToSpace(id);
              }
            },
            base::Unretained(coordinator_), space.id),
        base::BindRepeating(&LumenSpacesBarView::ShowSpaceContextMenu,
                            base::Unretained(this), space.id));
    AddChildView(std::move(btn));
  }

  if (!compact_mode_) {
    class AddSpaceButton : public views::LabelButton {
     public:
      explicit AddSpaceButton(PressedCallback callback)
          : views::LabelButton(std::move(callback), u"+") {
        label()->SetSubpixelRenderingEnabled(false);
      }
      ~AddSpaceButton() override = default;
    };

    std::unique_ptr<views::LabelButton> add_btn =
        std::make_unique<AddSpaceButton>(base::BindRepeating(
            &LumenSpacesBarView::OnAddSpacePressed, base::Unretained(this)));
    add_btn->SetMinSize(gfx::Size(26, 28));
    add_btn->SetMaxSize(gfx::Size(26, 28));
    add_btn->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    add_btn->SetTooltipText(u"New Space");
    add_btn->SetAccessibleName(u"New Space");
    add_btn->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 2, 0, 2));
    add_button_ = AddChildView(std::move(add_btn));
  }

  InvalidateLayout();
}

void LumenSpacesBarView::OnAddSpacePressed() {
  if (!coordinator_ || !add_button_) {
    return;
  }
  LumenSpaceEditorBubble::Show(add_button_, views::BubbleBorder::LEFT_BOTTOM,
                               coordinator_, std::nullopt);
}

void LumenSpacesBarView::ShowSpaceContextMenu(
    const std::string& space_id,
    views::View* source,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  if (!coordinator_ || !coordinator_->service()) {
    return;
  }
  auto delegate = std::make_unique<SpaceContextMenuDelegate>(
      coordinator_, source, space_id);
  auto* raw_delegate = delegate.get();
  // Keep delegate alive via MenuModel subclass or member.
  class OwnedMenuModel : public ui::SimpleMenuModel {
   public:
    explicit OwnedMenuModel(std::unique_ptr<SpaceContextMenuDelegate> del)
        : ui::SimpleMenuModel(del.get()), owned_delegate_(std::move(del)) {}
    ~OwnedMenuModel() override = default;

   private:
    std::unique_ptr<SpaceContextMenuDelegate> owned_delegate_;
  };

  auto model = std::make_unique<OwnedMenuModel>(std::move(delegate));
  model->AddItem(kMenuCmdEditSpace, u"Edit Space...");
  if (raw_delegate->IsCommandIdEnabled(kMenuCmdDeleteSpace)) {
    model->AddItem(kMenuCmdDeleteSpace, u"Delete Space");
  }
  if (BrowserView* bv = BrowserView::GetBrowserViewForBrowser(browser_);
      bv && bv->tab_strip_view()) {
    context_menu_hover_lock_ = bv->tab_strip_view()->GetExpandOnHoverLock(
        ExpandOnHoverLockType::kKeepExpanded);
  }
  context_menu_model_ = std::move(model);
  context_menu_runner_ = std::make_unique<views::MenuRunner>(
      context_menu_model_.get(), views::MenuRunner::CONTEXT_MENU,
      base::BindRepeating(
          [](LumenSpacesBarView* bar) {
            if (bar) {
              bar->context_menu_hover_lock_.reset();
            }
          },
          base::Unretained(this)));
  context_menu_runner_->RunMenuAt(
      source->GetWidget(), nullptr, gfx::Rect(point, gfx::Size()),
      views::MenuAnchorPosition::kTopLeft, source_type);
}

BEGIN_METADATA(LumenSpacesBarView)
END_METADATA

// -----------------------------------------------------------------------------
// LumenSpacesPillButton
// -----------------------------------------------------------------------------

LumenSpacesPillButton::LumenSpacesPillButton(BrowserWindowInterface* browser)
    : views::LabelButton(
          base::BindRepeating(&LumenSpacesPillButton::OnButtonPressed,
                              base::Unretained(this)),
          u""),
      browser_(browser),
      coordinator_(LumenSpacesCoordinator::From(browser)) {
  label()->SetSubpixelRenderingEnabled(false);
  SetBackground(views::CreateRoundedRectBackground(
      SkColorSetA(SK_ColorGRAY, 32), 12));
  SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(4, 10)));
  SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 4, 0, 4));
  SetTooltipText(u"Switch Lumen Space");

  if (coordinator_) {
    coordinator_observation_.Observe(coordinator_);
  }
  UpdateLabel();
}

LumenSpacesPillButton::~LumenSpacesPillButton() = default;

void LumenSpacesPillButton::OnActiveSpaceChanged(const LumenSpace& space) {
  UpdateLabel();
}

void LumenSpacesPillButton::OnSpacesListChanged() {
  UpdateLabel();
}

void LumenSpacesPillButton::UpdateLabel() {
  if (!coordinator_) {
    SetVisible(false);
    return;
  }
  const LumenSpace* active = coordinator_->GetActiveSpace();
  if (!active) {
    SetText(u"Space");
    return;
  }
  std::u16string text = active->emoji.empty()
                            ? active->name
                            : (active->emoji + u" " + active->name);
  SetText(text);
  SetAccessibleName(u"Space: " + active->name);
}

void LumenSpacesPillButton::OnButtonPressed() {
  if (!coordinator_ || !coordinator_->service()) {
    return;
  }
  std::vector<std::string> space_ids;
  for (const LumenSpace& space : coordinator_->service()->spaces()) {
    space_ids.push_back(space.id);
  }

  class OwnedPillMenuModel : public ui::SimpleMenuModel {
   public:
    explicit OwnedPillMenuModel(std::unique_ptr<PillDropdownMenuDelegate> del)
        : ui::SimpleMenuModel(del.get()), owned_delegate_(std::move(del)) {}
    ~OwnedPillMenuModel() override = default;

   private:
    std::unique_ptr<PillDropdownMenuDelegate> owned_delegate_;
  };

  auto delegate = std::make_unique<PillDropdownMenuDelegate>(
      coordinator_, this, space_ids);
  auto model = std::make_unique<OwnedPillMenuModel>(std::move(delegate));

  const auto& spaces = coordinator_->service()->spaces();
  for (size_t i = 0; i < spaces.size(); ++i) {
    const std::u16string label = spaces[i].emoji.empty()
                                     ? spaces[i].name
                                     : (spaces[i].emoji + u" " + spaces[i].name);
    model->AddCheckItem(kPillBaseSwitchCmd + static_cast<int>(i), label);
  }
  model->AddSeparator(ui::NORMAL_SEPARATOR);
  model->AddItem(kPillCmdNewSpace, u"New Space...");
  model->AddItem(kPillCmdEditCurrent, u"Edit Current Space...");

  menu_model_ = std::move(model);
  menu_runner_ = std::make_unique<views::MenuRunner>(
      menu_model_.get(), views::MenuRunner::COMBOBOX);
  menu_runner_->RunMenuAt(
      GetWidget(), nullptr, GetAnchorBoundsInScreen(),
      views::MenuAnchorPosition::kTopLeft, ui::mojom::MenuSourceType::kMouse);
}

BEGIN_METADATA(LumenSpacesPillButton)
END_METADATA

}  // namespace lumen
