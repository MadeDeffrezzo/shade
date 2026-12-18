// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/settings/settings_ayu.h"

#include "lang_auto.h"
#include "ayu/ui/settings/ayu_builder.h"
#include "ayu/ui/settings/settings_ayu_utils.h"
#include "ayu/ui/settings/settings_main.h"
#include "ayu/ui/ayu_userpic.h"
#include "ayu/ayu_settings.h"
#include "shade/shade_messages_log.h"
#include "shade/shade_messages_log_db.h"
#include "shade/shade_settings.h"
#include "shade/shade_privacy.h"
#include "core/core_settings.h"
#include "core/core_settings_proxy.h"
#include "calls/calls_instance.h"
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QInputDialog>
#include <QtWidgets/QLineEdit>
#include <crl/crl_async.h>
#include <crl/crl_on_main.h>
#include "shade/shade_performance.h"
#include "ui/widgets/labels.h"
#include <QtCore/QTimer>
#include <QtCore/QSaveFile>
#include <QtCore/QDateTime>
#include <QtWidgets/QFileDialog>
#include "ui/power_saving.h"
#include "boxes/peer_list_box.h"
#include "core/application.h"
#include "data/data_user.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "settings/settings_builder.h"
#include "settings/settings_common.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/text/text.h"
#include "ui/widgets/menu/menu_item_base.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/painter.h"
#include "ui/vertical_list.h"
#include "window/window_session_controller.h"

#include "styles/style_ayu_icons.h"
#include "styles/style_ayu_styles.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_window.h"

namespace Settings {

using namespace Builder;
using namespace AyuBuilder;

namespace {

struct GhostPickerState {
	rpl::variable<uint64> selectedUserId;
	base::unique_qptr<Ui::PopupMenu> menu;
	Ui::LinkButton *pickerButton = nullptr;
	Fn<void()> refreshCheckboxes;
};

struct AccountUserpicGeometry {
	QRect outer;
	QRect inner;
};

[[nodiscard]] AccountUserpicGeometry AccountUserpic(int height) {
	const auto line = st::mainMenuAccountLine;
	const auto skip = 2 * line + st::lineWidth;
	const auto full = st::mainMenuAccountSize + 2 * skip;
	const auto outer = QRect(
		st::defaultWhoRead.photoLeft
			+ (st::defaultWhoRead.photoSize - full) / 2,
		(height - full) / 2,
		full,
		full);
	return {
		.outer = outer,
		.inner = QRect(
			outer.x() + skip,
			outer.y() + skip,
			st::mainMenuAccountSize,
			st::mainMenuAccountSize),
	};
}

void PaintAccountOutline(Painter &p, QRect outer) {
	const auto line = st::mainMenuAccountLine;
	const auto shift = st::lineWidth + (line * 0.5);
	const auto rect = QRectF(outer).marginsRemoved(QMarginsF(
		shift,
		shift,
		shift,
		shift));
	auto hq = PainterHighQualityEnabler(p);
	auto pen = st::windowBgActive->p;
	pen.setWidthF(line);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	AyuUserpic::PaintShape(p, rect);
}

class AccountAction final : public Ui::Menu::ItemBase {
public:
	AccountAction(
		not_null<Ui::Menu::Menu*> parent,
		const style::Menu &st,
		UserData *user,
		bool active,
		Fn<void()> callback);

protected:
	int contentHeight() const override;

private:
	void paint(Painter &&p);

	UserData *_user = nullptr;
	mutable Ui::PeerUserpicView _userpicView;
	const bool _active = false;
	const style::Menu &_st;
	Ui::Text::String _text;
	const int _height = 0;

};

class GlobalAction final : public Ui::Menu::ItemBase {
public:
	GlobalAction(
		not_null<Ui::Menu::Menu*> parent,
		const style::Menu &st,
		const QString &text,
		bool active,
		Fn<void()> callback);

protected:
	int contentHeight() const override;

private:
	void paint(Painter &&p);

	const bool _active = false;
	const style::Menu &_st;
	Ui::Text::String _text;
	const int _height = 0;

};

AccountAction::AccountAction(
		not_null<Ui::Menu::Menu*> parent,
		const style::Menu &st,
		UserData *user,
		bool active,
		Fn<void()> callback)
: ItemBase(parent, st)
, _user(user)
, _active(active)
, _st(st)
, _height(st::defaultWhoRead.photoSkip * 2 + st::defaultWhoRead.photoSize) {
	setAcceptBoth(true);
	fitToMenuWidth();

	_text.setText(_st.itemStyle, user->name());
	const auto goodWidth = st::defaultWhoRead.nameLeft
		+ _text.maxWidth()
		+ _st.itemPadding.right();
	setMinWidth(std::clamp(goodWidth, _st.widthMin, _st.widthMax));

	setActionTriggered(std::move(callback));

	paintRequest(
	) | rpl::on_next([=] {
		paint(Painter(this));
	}, lifetime());

	enableMouseSelecting();
}

int AccountAction::contentHeight() const {
	return _height;
}

void AccountAction::paint(Painter &&p) {
	const auto selected = isSelected();
	if (selected && _st.itemBgOver->c.alpha() < 255) {
		p.fillRect(0, 0, width(), _height, _st.itemBg);
	}
	const auto bg = selected ? _st.itemBgOver : _st.itemBg;
	p.fillRect(0, 0, width(), _height, bg);
	if (isEnabled()) {
		paintRipple(p, 0, 0);
	}

	const auto userpic = AccountUserpic(_height);
	_user->paintUserpicLeft(
		p,
		_userpicView,
		userpic.inner.x(),
		userpic.inner.y(),
		width(),
		userpic.inner.width());
	if (_active) {
		PaintAccountOutline(p, userpic.outer);
	}

	p.setPen(selected ? _st.itemFgOver : _st.itemFg);
	_text.drawLeftElided(
		p,
		st::defaultWhoRead.nameLeft,
		(_height - _st.itemStyle.font->height) / 2,
		width() - st::defaultWhoRead.nameLeft - _st.itemPadding.right(),
		width());
}

GlobalAction::GlobalAction(
		not_null<Ui::Menu::Menu*> parent,
		const style::Menu &st,
		const QString &text,
		bool active,
		Fn<void()> callback)
: ItemBase(parent, st)
, _active(active)
, _st(st)
, _height(st::defaultWhoRead.photoSkip * 2 + st::defaultWhoRead.photoSize) {
	setAcceptBoth(true);
	fitToMenuWidth();

	_text.setText(_st.itemStyle, text);
	const auto goodWidth = st::defaultWhoRead.nameLeft
		+ _text.maxWidth()
		+ _st.itemPadding.right();
	setMinWidth(std::clamp(goodWidth, _st.widthMin, _st.widthMax));

	setActionTriggered(std::move(callback));

	paintRequest(
	) | rpl::on_next([=] {
		paint(Painter(this));
	}, lifetime());

	enableMouseSelecting();
}

int GlobalAction::contentHeight() const {
	return _height;
}

void GlobalAction::paint(Painter &&p) {
	const auto selected = isSelected();
	if (selected && _st.itemBgOver->c.alpha() < 255) {
		p.fillRect(0, 0, width(), _height, _st.itemBg);
	}
	const auto bg = selected ? _st.itemBgOver : _st.itemBg;
	p.fillRect(0, 0, width(), _height, bg);
	if (isEnabled()) {
		paintRipple(p, 0, 0);
	}

	const auto userpic = AccountUserpic(_height);
	{
		auto hq = PainterHighQualityEnabler(p);
		const auto rect = QRectF(userpic.inner);
		auto gradient = QLinearGradient(rect.topLeft(), rect.bottomLeft());
		gradient.setStops({
			{ 0., st::historyPeer5UserpicBg->c },
			{ 1., st::historyPeer5UserpicBg2->c },
		});
		p.setPen(Qt::NoPen);
		p.setBrush(gradient);
		AyuUserpic::PaintShape(p, rect);
	}
	{
		auto hq = PainterHighQualityEnabler(p);
		p.drawImage(
			userpic.inner,
			st::ayuGhostModeGlobalIcon.instance(st::historyPeerUserpicFg->c));
	}
	if (_active) {
		PaintAccountOutline(p, userpic.outer);
	}

	p.setPen(selected ? _st.itemFgOver : _st.itemFg);
	_text.drawLeftElided(
		p,
		st::defaultWhoRead.nameLeft,
		(_height - _st.itemStyle.font->height) / 2,
		width() - st::defaultWhoRead.nameLeft - _st.itemPadding.right(),
		width());
}

QString GetAccountName(uint64 userId) {
	for (const auto &account : Core::App().domain().orderedAccounts()) {
		if (account->sessionExists()
			&& account->session().userId().bare == userId) {
			return account->session().user()->name();
		}
	}
	return u"Unknown"_q;
}

QString PickerLabel(uint64 userId) {
	return (userId == 0)
		? tr::ayu_GhostModeGlobalSettings(tr::now)
		: GetAccountName(userId);
}

void SelectGhostProfile(
		not_null<Window::SessionController*> controller,
		not_null<GhostPickerState*> state,
		uint64 userId) {
	if (state->selectedUserId.current() == userId) {
		return;
	}

	const auto wasGlobal = (state->selectedUserId.current() == 0);
	const auto nowGlobal = (userId == 0);

	AyuSettings::getInstance().setUseGlobalGhostMode(nowGlobal);

	state->selectedUserId = userId;

	state->pickerButton->setText(PickerLabel(userId));

	state->refreshCheckboxes();

	if (wasGlobal != nowGlobal) {
		controller->showToast(nowGlobal
			? tr::ayu_GhostModeSwitchedToGlobalSettings(tr::now)
			: tr::ayu_GhostModeSwitchedToIndividualSettings(tr::now));
	}
}

void BuildGhostEssentials(SectionBuilder &builder) {
	builder.add([](const BuildContext &ctx) {
		v::match(ctx, [&](const WidgetContext &wctx) {
			const auto container = wctx.container;
			const auto controller = wctx.controller;

			auto activeCount = 0;
			for (const auto &account : Core::App().domain().orderedAccounts()) {
				if (account->sessionExists()) {
					++activeCount;
				}
			}

			if (activeCount <= 1
				&& !AyuSettings::getInstance().useGlobalGhostMode()) {
				const auto userId = controller->session().userId().bare;
				const auto &src = AyuSettings::ghost(userId);
				auto &dst = AyuSettings::ghost(0);
				dst.setSendReadMessages(src.sendReadMessages());
				dst.setSendReadStories(src.sendReadStories());
				dst.setSendOnlinePackets(src.sendOnlinePackets());
				dst.setSendUploadProgress(src.sendUploadProgress());
				dst.setSendOfflinePacketAfterOnline(src.sendOfflinePacketAfterOnline());
				dst.setMarkReadAfterAction(src.markReadAfterAction());
				dst.setUseScheduledMessages(src.useScheduledMessages());
				dst.setSendWithoutSound(src.sendWithoutSound());
				dst.setSuggestGhostModeBeforeViewingStory(src.suggestGhostModeBeforeViewingStory());
				dst.setSendReadMessagesLocked(src.sendReadMessagesLocked());
				dst.setSendReadStoriesLocked(src.sendReadStoriesLocked());
				dst.setSendOnlinePacketsLocked(src.sendOnlinePacketsLocked());
				dst.setSendUploadProgressLocked(src.sendUploadProgressLocked());
				dst.setSendOfflinePacketAfterOnlineLocked(src.sendOfflinePacketAfterOnlineLocked());
				AyuSettings::getInstance().setUseGlobalGhostMode(true);
			}

			const auto isGlobal = AyuSettings::getInstance().useGlobalGhostMode();
			const auto initialUserId = isGlobal
				? uint64(0)
				: controller->session().userId().bare;

			const auto state = container->lifetime().make_state<GhostPickerState>();
			state->selectedUserId = initialUserId;

			const auto title = AddSubsectionTitle(
				container,
				tr::ayu_GhostEssentialsHeader());

			const auto pickerButton = Ui::CreateChild<Ui::LinkButton>(
				container.get(),
				PickerLabel(initialUserId),
				st::ghostPickerButton);
			state->pickerButton = pickerButton;

			const auto arrow = Ui::CreateChild<Ui::AbstractButton>(
				container.get());
			{
				const auto &icon = st::ghostPickerArrow;
				arrow->resize(icon.size());
				arrow->paintRequest(
				) | rpl::on_next([=, &icon] {
					auto p = QPainter(arrow);
					icon.paint(p, 0, 0, arrow->width());
				}, arrow->lifetime());
			}
			arrow->setCursor(style::cur_pointer);

			const auto showPicker = activeCount > 1;
			pickerButton->setVisible(showPicker);
			arrow->setVisible(showPicker);

			rpl::combine(
				title->geometryValue(),
				container->widthValue(),
				pickerButton->naturalWidthValue()
			) | rpl::on_next([=](QRect r, int width, int natural) {
				const auto space = st::normalFont->spacew / 2;
				pickerButton->resizeToNaturalWidth(width / 2);
				pickerButton->moveToRight(
					st::defaultSubsectionTitlePadding.right()
						+ arrow->width()
						+ space,
					r.y() + (r.height() - pickerButton->height()) / 2,
					width);
				arrow->moveToLeft(
					pickerButton->x() + pickerButton->width() + space,
					r.y() + (r.height() - arrow->height()) / 2);
			}, pickerButton->lifetime());

			auto checkboxes = std::vector{
				NestedEntry{
					tr::ayu_DontReadMessages(tr::now),
					[state] { return !AyuSettings::ghost(state->selectedUserId.current()).sendReadMessages(); },
					[state](bool v) { AyuSettings::ghost(state->selectedUserId.current()).setSendReadMessages(!v); },
					[state] { return AyuSettings::ghost(state->selectedUserId.current()).sendReadMessagesLocked(); },
					[state](bool v) { AyuSettings::ghost(state->selectedUserId.current()).setSendReadMessagesLocked(v); }
				},
				NestedEntry{
					tr::ayu_DontReadStories(tr::now),
					[state] { return !AyuSettings::ghost(state->selectedUserId.current()).sendReadStories(); },
					[state](bool v) { AyuSettings::ghost(state->selectedUserId.current()).setSendReadStories(!v); },
					[state] { return AyuSettings::ghost(state->selectedUserId.current()).sendReadStoriesLocked(); },
					[state](bool v) { AyuSettings::ghost(state->selectedUserId.current()).setSendReadStoriesLocked(v); }
				},
				NestedEntry{
					tr::ayu_DontSendOnlinePackets(tr::now),
					[state] { return !AyuSettings::ghost(state->selectedUserId.current()).sendOnlinePackets(); },
					[state](bool v) { AyuSettings::ghost(state->selectedUserId.current()).setSendOnlinePackets(!v); },
					[state] { return AyuSettings::ghost(state->selectedUserId.current()).sendOnlinePacketsLocked(); },
					[state](bool v) { AyuSettings::ghost(state->selectedUserId.current()).setSendOnlinePacketsLocked(v); }
				},
				NestedEntry{
					tr::ayu_DontSendUploadProgress(tr::now),
					[state] { return !AyuSettings::ghost(state->selectedUserId.current()).sendUploadProgress(); },
					[state](bool v) { AyuSettings::ghost(state->selectedUserId.current()).setSendUploadProgress(!v); },
					[state] { return AyuSettings::ghost(state->selectedUserId.current()).sendUploadProgressLocked(); },
					[state](bool v) { AyuSettings::ghost(state->selectedUserId.current()).setSendUploadProgressLocked(v); }
				},
				NestedEntry{
					tr::ayu_SendOfflinePacketAfterOnline(tr::now),
					[state] { return AyuSettings::ghost(state->selectedUserId.current()).sendOfflinePacketAfterOnline(); },
					[state](bool v) { AyuSettings::ghost(state->selectedUserId.current()).setSendOfflinePacketAfterOnline(v); },
					[state] { return AyuSettings::ghost(state->selectedUserId.current()).sendOfflinePacketAfterOnlineLocked(); },
					[state](bool v) { AyuSettings::ghost(state->selectedUserId.current()).setSendOfflinePacketAfterOnlineLocked(v); }
				},
			};

			auto collapsible = AddCollapsibleToggle(
				container,
				tr::ayu_GhostModeToggle(),
				std::move(checkboxes),
				true,
				tr::ayu_GhostModeOptionShiftDescription(tr::now));
			state->refreshCheckboxes = std::move(collapsible.refresh);
			if (wctx.highlights && collapsible.widget) {
				wctx.highlights->push_back(std::make_pair(
					u"ayu/ghostModeToggle"_q,
					HighlightEntry{ collapsible.widget, {} }));
			}

			const auto markReadButton = AddButtonWithIcon(
				container,
				tr::ayu_MarkReadAfterAction(),
				st::settingsButtonNoIcon);
			if (wctx.highlights) {
				wctx.highlights->push_back(std::make_pair(
					u"ayu/markReadAfterAction"_q,
					HighlightEntry{ markReadButton.get(), {} }));
			}
			markReadButton->toggleOn(
				state->selectedUserId.value()
				| rpl::map([](uint64 id) {
					return AyuSettings::ghost(id).markReadAfterActionValue();
				}) | rpl::flatten_latest()
			)->toggledValue(
			) | rpl::filter(
				[=](bool enabled) {
					return enabled != AyuSettings::ghost(state->selectedUserId.current()).markReadAfterAction();
				}
			) | on_next(
				[=](bool enabled) {
					auto &ghost = AyuSettings::ghost(state->selectedUserId.current());
					ghost.setMarkReadAfterAction(enabled);
					if (enabled) {
						ghost.setUseScheduledMessages(false);
					}
				},
				container->lifetime());
			AddSkip(container);
			AddDividerText(container, tr::ayu_MarkReadAfterActionDescription());

			AddSkip(container);
			const auto scheduleButton = AddButtonWithIcon(
				container,
				tr::ayu_UseScheduledMessages(),
				st::settingsButtonNoIcon);
			if (wctx.highlights) {
				wctx.highlights->push_back(std::make_pair(
					u"ayu/useScheduledMessages"_q,
					HighlightEntry{ scheduleButton.get(), {} }));
			}
			scheduleButton->toggleOn(
				state->selectedUserId.value()
				| rpl::map([](uint64 id) {
					return AyuSettings::ghost(id).useScheduledMessagesValue();
				}) | rpl::flatten_latest()
			)->toggledValue(
			) | rpl::filter(
				[=](bool enabled) {
					return enabled != AyuSettings::ghost(state->selectedUserId.current()).useScheduledMessages();
				}
			) | on_next(
				[=](bool enabled) {
					auto &ghost = AyuSettings::ghost(state->selectedUserId.current());
					ghost.setUseScheduledMessages(enabled);
					if (enabled) {
						ghost.setMarkReadAfterAction(false);
					}
				},
				container->lifetime());
			AddSkip(container);
			AddDividerText(container, tr::ayu_UseScheduledMessagesDescription());

			AddSkip(container);
			const auto silentOptions = std::vector<QString>{
				tr::ayu_SendWithoutSoundByDefaultNever(tr::now),
				tr::ayu_SendWithoutSoundByDefaultInGhostMode(tr::now),
				tr::ayu_SendWithoutSoundByDefaultAlways(tr::now),
			};
			auto silentOptionText = state->selectedUserId.value(
			) | rpl::map([=](uint64 id) {
				return AyuSettings::ghost(id).sendWithoutSoundValue(
				) | rpl::map([=](SendWithoutSoundOption value) {
					return OptionAt(silentOptions, static_cast<int>(value));
				});
			}) | rpl::flatten_latest();
			const auto silentButton = AddButtonWithLabel(
				container,
				tr::ayu_SendWithoutSoundByDefault(),
				std::move(silentOptionText),
				st::settingsButtonNoIcon);
			if (wctx.highlights) {
				wctx.highlights->push_back(std::make_pair(
					u"ayu/sendWithoutSound"_q,
					HighlightEntry{ silentButton.get(), {} }));
			}
			silentButton->addClickHandler([=] {
				controller->show(Box([=](not_null<Ui::GenericBox*> box) {
					const auto save = [=](int index) {
						AyuSettings::ghost(state->selectedUserId.current()
						).setSendWithoutSound(
							static_cast<SendWithoutSoundOption>(index));
					};
					SingleChoiceBox(box, {
						.title = tr::ayu_SendWithoutSoundByDefault(),
						.options = silentOptions,
						.initialSelection = static_cast<int>(
							AyuSettings::ghost(state->selectedUserId.current()
							).sendWithoutSound()),
						.callback = save,
					});
				}));
			});
			AddSkip(container);
			AddDividerText(container, tr::ayu_SendWithoutSoundByDefaultDescription());

			AddSkip(container);
			const auto suggestGhostModeButton = AddButtonWithIcon(
				container,
				tr::ayu_SuggestGhostModeBeforeViewingStory(),
				st::settingsButtonNoIcon);
			if (wctx.highlights) {
				wctx.highlights->push_back(std::make_pair(
					u"ayu/suggestGhostModeBeforeViewingStory"_q,
					HighlightEntry{ suggestGhostModeButton.get(), {} }));
			}
			suggestGhostModeButton->toggleOn(
				state->selectedUserId.value()
				| rpl::map([](uint64 id) {
					return AyuSettings::ghost(id).suggestGhostModeBeforeViewingStoryValue();
				}) | rpl::flatten_latest()
			)->toggledValue(
			) | rpl::filter(
				[=](bool enabled) {
					return enabled != AyuSettings::ghost(state->selectedUserId.current()).suggestGhostModeBeforeViewingStory();
				}
			) | on_next(
				[=](bool enabled) {
					AyuSettings::ghost(state->selectedUserId.current()).setSuggestGhostModeBeforeViewingStory(enabled);
				},
				container->lifetime());
			AddSkip(container);
			AddDividerText(container, tr::ayu_SuggestGhostModeBeforeViewingStoryDescription());

			const auto showMenu = [=] {
				state->menu = base::make_unique_q<Ui::PopupMenu>(
					pickerButton,
					st::defaultPopupMenu);

				state->menu->addAction(
					base::make_unique_q<GlobalAction>(
						state->menu->menu(),
						st::defaultPopupMenu.menu,
						tr::ayu_GhostModeGlobalSettings(tr::now),
						state->selectedUserId.current() == 0,
						[=] { SelectGhostProfile(controller, state, 0); }));

				for (const auto &account : Core::App().domain().orderedAccounts()) {
					if (!account->sessionExists()) {
						continue;
					}
					const auto user = account->session().user();
					const auto id = account->session().userId().bare;
					state->menu->addAction(
						base::make_unique_q<AccountAction>(
							state->menu->menu(),
							st::defaultPopupMenu.menu,
							user,
							state->selectedUserId.current() == id,
							[=] { SelectGhostProfile(controller, state, id); }));
				}

				state->menu->popup(
					pickerButton->mapToGlobal(
						QPoint(pickerButton->width(), pickerButton->height())));
			};
			pickerButton->setClickedCallback(showMenu);
			arrow->setClickedCallback(showMenu);
		}, [&](const SearchContext &sctx) {
			sctx.entries->push_back({
				.id = u"ayu/ghostModeToggle"_q,
				.title = tr::ayu_GhostModeToggle(tr::now),
				.section = sctx.sectionId,
			});
			sctx.entries->push_back({
				.id = u"ayu/markReadAfterAction"_q,
				.title = tr::ayu_MarkReadAfterAction(tr::now),
				.section = sctx.sectionId,
			});
			sctx.entries->push_back({
				.id = u"ayu/useScheduledMessages"_q,
				.title = tr::ayu_UseScheduledMessages(tr::now),
				.section = sctx.sectionId,
			});
			sctx.entries->push_back({
				.id = u"ayu/sendWithoutSound"_q,
				.title = tr::ayu_SendWithoutSoundByDefault(tr::now),
				.section = sctx.sectionId,
			});
			sctx.entries->push_back({
				.id = u"ayu/suggestGhostModeBeforeViewingStory"_q,
				.title = tr::ayu_SuggestGhostModeBeforeViewingStory(tr::now),
				.section = sctx.sectionId,
			});
		});
	});
}

void BuildPerformance(SectionBuilder &builder, AyuSectionBuilder &ayu) {
	using F = Shade::Feature;
	const auto toggle = [&](F feature, QString key, QString title) {
		ayu.addToggle({
			.id = u"shade/"_q + key,
			.title = rpl::single(std::move(title)),
			.getter = [=] { return Shade::Enabled(feature); },
			.setter = [=](bool enabled) { Shade::SetEnabled(feature, enabled); },
		});
	};

	using O = Shade::Option;
	const auto choose = [&](O key, QString id, QString title, std::vector<QString> options) {
		ayu.addChooseButton({
			.id = u"shade/"_q + id,
			.title = rpl::single(QString(title)),
			.boxTitle = rpl::single(std::move(title)),
			.initialSelection = Shade::Choice(key),
			.options = std::move(options),
			.setter = [=](int index) { Shade::Choose(key, index); },
		});
	};
	const auto power = [&](PowerSaving::Flag flag, QString id, QString title) {
		ayu.addToggle({
			.id = u"shade/"_q + id,
			.title = rpl::single(std::move(title)),
			.getter = [=] { return !(PowerSaving::Current() & flag); },
			.setter = [=](bool enabled) {
				const auto current = PowerSaving::Current();
				PowerSaving::Set(enabled ? current & ~PowerSaving::Flags(flag) : current | flag);
				Core::App().saveSettingsDelayed();
			},
		});
	};
	builder.addSubsectionTitle(rpl::single(u"Производительность"_q));
	ayu.addChooseButton({
		.id = u"shade/profile"_q,
		.title = rpl::single(u"Память и предзагрузка видео"_q),
		.boxTitle = rpl::single(u"Профиль производительности"_q),
		.initialSelection = Shade::Profile(),
		.options = { u"Экономный"_q, u"Сбалансированный"_q, u"Плавная прокрутка"_q },
		.setter = [](int index) { Shade::SetProfile(index); },
	});
	choose(O::Budget, u"budget"_q, u"Порог экономии ОЗУ"_q, {
		u"Без порога"_q, u"300 МиБ"_q, u"500 МиБ"_q, u"750 МиБ"_q, u"1 ГиБ"_q });
	toggle(F::SharePhotos, u"sharePhotos"_q, u"Использовать общую память для одинаковых фото"_q);
	toggle(F::AdaptiveRam, u"adaptiveRam"_q, u"Экономить память при загрузке ОЗУ от 85 %"_q);
	toggle(F::Battery, u"battery"_q, u"Снижать предзагрузку на батарее"_q);
	toggle(F::WeakDevice, u"weakDevice"_q, u"Экономия ресурсов на слабом ПК"_q);
	toggle(F::LowPreload, u"lowPreload"_q, u"Минимальная предзагрузка видео"_q);
	toggle(F::Monitor, u"monitorHistory"_q, u"Графики CPU и памяти за час"_q);
	toggle(F::BackgroundTrim, u"backgroundTrim"_q, u"Освобождать память при сворачивании"_q);
	toggle(F::PressureTrim, u"pressureTrim"_q, u"Сжимать рабочий набор при загрузке ОЗУ от 90 %"_q);
	toggle(F::PruneVideoAvatars, u"pruneVideoAvatars"_q, u"Освобождать видеоаватары за пределами списка"_q);
	toggle(F::TrimUserpics, u"trimUserpics"_q, u"Очищать кеш аватаров при освобождении памяти"_q);
	toggle(F::LightPhotoPreload, u"lightPhotoPreload"_q, u"Предзагружать меньше соседних фотографий"_q);
	toggle(F::SmallVideoThreads, u"smallVideoThreads"_q, u"Ограничивать потоки декодирования GIF и небольших видео"_q);
	toggle(F::BoundDecodeQueue, u"boundDecodeQueue"_q, u"Ограничивать память очереди миниатюр"_q);
	toggle(F::BatchRepaints, u"batchRepaints"_q, u"Объединять перерисовки медиа и аватаров"_q);
	toggle(F::FastBackgroundTrim, u"fastBackgroundTrim"_q, u"Освобождать память через 30–60 секунд после сворачивания"_q);
	toggle(F::WarnOpenMiniApp, u"warnOpenMiniApp"_q, u"Предупреждать, если мини-приложение уже открыто"_q);
	if (const auto controller = builder.controller()) {
		builder.addButton({
			.id = u"shade/indexLog"_q,
			.title = rpl::single(u"Создать индексы журнала на диске"_q),
			.st = &st::settingsButtonNoIcon,
			.onClick = [=] {
				controller->show(Box([=](not_null<Ui::GenericBox*> box) {
					box->setTitle(rpl::single(u"Ускорить открытие журнала?"_q));
					box->addRow(object_ptr<Ui::FlatLabel>(box, rpl::single(
						u"Индексы займут дополнительное место на диске. Пока они создаются, запись новых сообщений в журнал может задержаться. Не закрывайте приложение до завершения."_q), st::boxLabel));
					box->addButton(rpl::single(u"Создать"_q), [=] {
						Shade::LogDb::BuildIndexes(crl::guard(controller, [=](bool ok) {
							controller->showToast(ok
								? u"Индексы журнала готовы"_q
								: u"Индексация уже идёт или недоступна"_q);
						}));
						box->closeBox();
					});
					box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
				}));
			},
		});
		builder.addButton({
			.id = u"shade/performanceSummary"_q,
			.title = rpl::single(u"Монитор ресурсов и подключений"_q),
			.st = &st::settingsButtonNoIcon,
			.onClick = [=] {
				controller->show(Box([](not_null<Ui::GenericBox*> box) {
					box->setTitle(rpl::single(u"Ресурсы Shade"_q));
					const auto label = box->addRow(object_ptr<Ui::FlatLabel>(
						box, rpl::single(Shade::PerformanceSummary()), st::boxLabel));
					const auto timer = new QTimer(box);
					QObject::connect(timer, &QTimer::timeout, label, [=] {
						label->setText(Shade::PerformanceSummary());
					});
					timer->start(2000);
					box->addButton(tr::lng_close(), [=] { box->closeBox(); });
					box->addLeftButton(rpl::single(u"Очистить кеш в памяти"_q), [] {
						Shade::ClearIdleCaches();
					});
				}));
			},
		});
	}

	if (const auto controller = builder.controller()) {
		const auto action = [&](QString id, QString title, Fn<void()> handler) {
			builder.addButton({
				.id = u"shade/"_q + id,
				.title = rpl::single(std::move(title)),
				.st = &st::settingsButtonNoIcon,
				.onClick = std::move(handler),
			});
		};
		using P = Shade::Privacy::Flag;
		ayu.addSectionDivider();
		builder.addSubsectionTitle(rpl::single(u"Безопасность и конфиденциальность"_q));
		const auto security = [&](P flag, QString name, QString title) {
			const auto button = builder.addButton({
				.id = u"shade/privacy/"_q + name,
				.title = rpl::single(std::move(title)),
				.st = &st::settingsButtonNoIcon,
			});
			if (!button) return;
			const auto state = button->lifetime().make_state<rpl::variable<bool>>(Shade::Privacy::Get(flag));
			button->toggleOn(state->value(), true);
			button->addClickHandler([=] {
				const auto guard = base::make_weak(button);
				const auto enabled = !Shade::Privacy::Get(flag);
				if (flag == P::Proxy && enabled && (Core::App().calls().currentCall()
						|| Core::App().calls().currentGroupCall())) {
					QMessageBox::information(nullptr, u"Shade"_q, u"Перед включением строгого прокси завершите звонок."_q);
					return;
				}
				if (flag == P::Retention && enabled && QMessageBox::question(nullptr, u"Очистка журнала"_q,
						u"Удалять записи всех аккаунтов старше %1 дней? Восстановить их из журнала будет нельзя."_q.arg(Shade::Privacy::Days()),
						QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
				if (flag == P::Encrypt && QMessageBox::question(nullptr, u"Шифрование журнала"_q,
						enabled ? u"После следующего запуска база будет привязана к этому профилю Windows. Сохраните резервную копию. Старые версии Shade не смогут открыть базу."_q
							: u"После следующего запуска база останется на диске без шифрования. Продолжить?"_q,
						QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
				if (!guard || !Shade::Privacy::Set(flag, enabled)) return;
				if (guard) *state = enabled;
				if (flag == P::Proxy) {
					const auto &proxy = Core::App().settings().proxy();
					const auto selected = proxy.selected();
					Core::App().setCurrentProxy(selected, proxy.settings());
				}
				if (flag == P::Retention && enabled) Shade::Privacy::Purge();
			});
		};
		security(P::Encrypt, u"encrypt"_q, u"Шифровать базу журнала со следующего запуска"_q);
		security(P::Pin, u"pin"_q, u"Запрашивать PIN при открытии журнала"_q);
		ayu.addToggle({
			.id = u"shade/privacy/capture"_q,
			.title = rpl::single(u"Скрывать окна Shade от захвата экрана"_q),
			.getter = [] { return AyuSettings::getInstance().streamerMode(); },
			.setter = [](bool enabled) { AyuSettings::getInstance().setStreamerMode(enabled); },
		});
		security(P::Clipboard, u"clipboard"_q, u"Очищать скопированное в Shade через 60 секунд"_q);
		security(P::Retention, u"retention"_q, u"Автоудаление удалённых сообщений и правок"_q);
		ayu.addChooseButton({
			.id = u"shade/privacy/days"_q,
			.title = rpl::single(u"Срок хранения записей"_q),
			.boxTitle = rpl::single(u"Срок хранения записей"_q),
			.initialSelection = Shade::Privacy::Days() == 7 ? 0 : Shade::Privacy::Days() == 90 ? 2 : 1,
			.options = { u"7 дней"_q, u"30 дней"_q, u"90 дней"_q },
			.setter = [](int i) {
				if (!Shade::Privacy::Authorize()) return;
				Shade::Privacy::SetDays(i == 0 ? 7 : i == 2 ? 90 : 30);
			},
		});
		security(P::Proxy, u"proxy"_q, u"Только через прокси Telegram для чатов и медиа"_q);
		builder.addDividerText(rpl::single(u"Без выбранного прокси чаты и медиа не подключатся. Личные звонки требуют SOCKS5, групповые отключены. Встроенный браузер и сторонние сервисы не входят в этот режим."_q));
		security(P::Export, u"export"_q, u"Защищать экспорт и копии базы паролем"_q);
		action(u"unlockExport"_q, u"Расшифровать копию экспорта"_q, [=] {
			const auto guard = base::make_weak(controller);
			if (!Shade::Privacy::Authorize() || !guard) return;
			const auto src = QFileDialog::getOpenFileName(nullptr, u"Архив Shade"_q, {}, u"Shade (*.shade)"_q);
			if (src.isEmpty() || !guard) return;
			auto pass = QInputDialog::getText(nullptr, u"Shade"_q, u"Пароль экспорта"_q, QLineEdit::Password).toUtf8();
			if (pass.isEmpty() || !guard) return;
			const auto dest = QFileDialog::getSaveFileName(nullptr, u"Сохранить без шифрования в новый файл"_q, src.chopped(6));
			if (dest.isEmpty() || !guard) return;
			crl::async([src, dest, pass, done = crl::guard(controller, [=](QString text) {
				controller->showToast(text);
			})]() mutable {
				auto result = Shade::Privacy::Unpack(src, dest, std::move(pass));
				crl::on_main([done = std::move(done), result]() mutable { done(result); });
			});
		});
		builder.addDividerText(rpl::single(u"Защищённые файлы .shade открываются через расшифровку выше. При потере пароля восстановление невозможно. Для копии зашифрованной базы включите пароль экспорта."_q));
		ayu.addSectionDivider();
		builder.addSubsectionTitle(rpl::single(u"Диагностика"_q));
		action(u"saveDiagnostics"_q, u"Сохранить отчёт без переписки"_q, [=] {
			const auto guard = base::make_weak(controller);
			const auto directory = QFileDialog::getExistingDirectory(nullptr, u"Папка для отчёта"_q);
			if (directory.isEmpty() || !guard) {
				return;
			}
			const auto name = directory + u"/Shade-diagnostics-%1.txt"_q.arg(QDateTime::currentMSecsSinceEpoch());
			auto file = QSaveFile(name);
			const auto data = Shade::DiagnosticText().toUtf8();
			const auto ok = file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
			controller->showToast(ok ? u"Отчёт сохранён"_q : u"Не удалось сохранить отчёт"_q);
		});
		ayu.addSectionDivider();
		builder.addSubsectionTitle(rpl::single(u"Обслуживание журнала"_q));
		toggle(F::FullText, u"fullText"_q, u"Искать по словам во временном индексе FTS5"_q);
		builder.addDividerText(rpl::single(u"Первый поиск создаёт временный индекс текущей вкладки. После закрытия журнала он освобождается. Без этой опции поиск работает по части текста."_q));
		toggle(F::Maintenance, u"maintenance"_q, u"Обслуживать SQLite в фоне при сворачивании"_q);
		choose(O::Revisions, u"revisions"_q, u"Лимит правок одного сообщения"_q, {
			u"100"_q, u"200"_q, u"500"_q, u"1 000"_q });
		builder.addDividerText(rpl::single(u"При новой правке старые версии сверх лимита удаляются. Копия базы включает все аккаунты. Экспорт содержит тексты удалённых сообщений текущего аккаунта. Выберите защищённую папку."_q));
		using Task = Shade::LogDb::Task;
		const auto db = [&](Task task, QString key, QString title, QString suffix) {
			action(key, title, [=] {
				const auto alive = base::make_weak(controller);
				if (!Shade::Privacy::Authorize() || !alive) return;
				auto pass = QByteArray();
				if (!suffix.isEmpty() && Shade::Privacy::Get(P::Export)) {
					pass = Shade::Privacy::Password();
					if (pass.isEmpty() || !alive) return;
				}
				const auto account = ID(controller->session().userId().bare & PeerId::kChatTypeMask);
				auto path = QString();
				if (!suffix.isEmpty()) {
					const auto guard = base::make_weak(controller);
					const auto dir = QFileDialog::getExistingDirectory(nullptr, title);
					if (dir.isEmpty() || !guard) {
						return;
					}
					path = dir + u"/Shade-%1."_q.arg(QDateTime::currentMSecsSinceEpoch()) + suffix + (pass.isEmpty() ? QString() : u".shade"_q);
				}
				Shade::LogDb::Run(task, account, path, crl::guard(controller, [=](QString text) {
					controller->showToast(text);
				}), std::move(pass));
			});
		};
		db(Task::Stats, u"logStats"_q, u"Статистика текущего аккаунта"_q, {});
		db(Task::Check, u"logCheck"_q, u"Проверить целостность базы"_q, {});
		db(Task::Backup, u"logBackup"_q, u"Резервная копия базы всех аккаунтов"_q, u"db"_q);
		db(Task::Json, u"logJson"_q, u"Экспорт удалённых сообщений в JSON"_q, u"json"_q);
		db(Task::Html, u"logHtml"_q, u"Экспорт удалённых сообщений в HTML"_q, u"html"_q);
	}
	ayu.addSectionDivider();
	builder.addSubsectionTitle(rpl::single(u"Оформление и анимация"_q));
	toggle(F::Minimal, u"minimal"_q, u"Минимум эффектов и видеоаватаров"_q);
	toggle(F::CompactDialogs, u"compactDialogs"_q, u"Компактный список чатов после перезапуска"_q);
	toggle(F::SlideChats, u"slideChats"_q, u"Анимация открытия чата"_q);
	toggle(F::SendAnimation, u"sendAnimation"_q, u"Анимация отправки сообщений"_q);
	toggle(F::BlurWallpaper, u"blurWallpaper"_q, u"Размытие обоев при загрузке темы"_q);
	toggle(F::Translucent, u"translucent"_q, u"Полупрозрачные служебные плашки темы"_q);
	toggle(F::StaticScroll, u"staticScroll"_q, u"Статичные аватары при прокрутке"_q);
	toggle(F::PauseMedia, u"pauseMedia"_q, u"Приостанавливать GIF при прокрутке"_q);
	toggle(F::SimpleScroll, u"simpleScroll"_q, u"Упрощать анимации при прокрутке"_q);
	power(PowerSaving::kEmojiChat, u"emojiChat"_q, u"Анимированные эмодзи в чате"_q);
	power(PowerSaving::kStickersChat, u"stickersChat"_q, u"Анимированные стикеры в чате"_q);
	power(PowerSaving::kEmojiReactions, u"reactions"_q, u"Анимация реакций"_q);
	power(PowerSaving::kChatEffects, u"effects"_q, u"Эффекты сообщений"_q);
	power(PowerSaving::kChatBackground, u"chatBackground"_q, u"Анимированный фон чата"_q);
	power(PowerSaving::kEmojiStatus, u"emojiStatus"_q, u"Анимация эмодзи-статуса"_q);
	power(PowerSaving::kEmojiPanel, u"emojiPanel"_q, u"Анимация панели эмодзи"_q);
	power(PowerSaving::kStickersPanel, u"stickersPanel"_q, u"Анимация панели стикеров"_q);
	power(PowerSaving::kChatSpoiler, u"spoiler"_q, u"Анимация спойлеров"_q);
	toggle(F::DialogVideo, u"dialogVideo"_q, u"Видеоаватары в списке чатов"_q);
	toggle(F::ChatVideo, u"chatVideo"_q, u"Видеоаватары в переписке"_q);
	toggle(F::LimitAvatarFps, u"limitAvatarFps"_q, u"Ограничить частоту видеоаватаров"_q);
	choose(O::Fps, u"avatarFps"_q, u"Предел кадров/с для аватаров"_q, {
		u"30"_q, u"60"_q, u"90"_q, u"120"_q });
	toggle(F::DialogMotion, u"dialogMotion"_q, u"Анимация в списке чатов"_q);
	toggle(F::LogPictures, u"logPictures"_q, u"Аватары в журнале удалений"_q);
	toggle(F::CompactLog, u"compactLog"_q, u"Компактные строки журнала"_q);
	toggle(F::PageLog, u"pageLog"_q, u"Показывать журнал по 50 записей"_q);

	ayu.addSectionDivider();
	builder.addSubsectionTitle(rpl::single(u"Резервное подключение"_q));
	toggle(F::DirectWeb, u"directWeb"_q, u"Telegram Web напрямую, без системного прокси"_q);
	toggle(F::WebSocket, u"webSocket"_q, u"Защищённый WebSocket (WSS)"_q);
	toggle(F::WebAlternates, u"webAlternates"_q, u"Резервные адреса Web K и Web A"_q);
	toggle(F::SecureHttp, u"secureHttp"_q, u"Резервный HTTPS"_q);
	toggle(F::AdaptiveRoute, u"adaptiveRoute"_q, u"Учитывать задержку и ошибки веб-маршрутов"_q);
	const auto routes = std::vector<QString>{ u"Автоматически"_q, u"Только штатная сеть"_q,
		u"WSS"_q, u"Web K"_q, u"Web A"_q, u"HTTPS"_q };
	choose(O::Route, u"preferredRoute"_q, u"Веб-маршрут для чатов"_q, routes);
	choose(O::MediaRoute, u"mediaRoute"_q, u"Веб-маршрут для медиа"_q, routes);
	builder.addDividerText(rpl::single(u"Выбранный веб-маршрут участвует вместе со штатным подключением со следующей попытки. При явном прокси Telegram эти маршруты не используются."_q));
	toggle(F::RememberRoute, u"rememberRoute"_q, u"Запоминать транспорт для каждого дата-центра"_q);
	if (const auto controller = builder.controller()) {
		builder.addButton({
			.id = u"shade/resetRoutes"_q,
			.title = rpl::single(u"Сбросить сохранённые маршруты"_q),
			.st = &st::settingsButtonNoIcon,
			.onClick = [=] {
				Shade::ResetRoutes();
				controller->showToast(u"Маршруты сброшены"_q);
			},
		});
	}
}

void BuildSpyEssentials(SectionBuilder &builder, AyuSectionBuilder &ayu) {
	builder.addSubsectionTitle(tr::ayu_SpyEssentialsHeader());

	ayu.addSettingToggle({
		.id = u"ayu/saveDeletedMessages"_q,
		.title = tr::ayu_SaveDeletedMessages(),
		.getter = &AyuSettings::saveDeletedMessages,
		.setter = &AyuSettings::setSaveDeletedMessages,
	});
	ayu.addSettingToggle({
		.id = u"ayu/saveMessagesHistory"_q,
		.title = tr::ayu_SaveMessagesHistory(),
		.getter = &AyuSettings::saveMessagesHistory,
		.setter = &AyuSettings::setSaveMessagesHistory,
	});

	// Shade: no saving in large groups, see Shade::DeletedGroupLimit().
	{
		const auto &limits = Shade::kDeletedGroupLimits;
		const auto current = ranges::find(limits, Shade::DeletedGroupLimit());
		ayu.addChooseButton({
			.id = u"shade/deletedGroupLimit"_q,
			.title = rpl::single(u"Сохранять удалённые и правки в группах"_q),
			.boxTitle = rpl::single(u"Сохранять удалённые и правки в группах"_q),
			.initialSelection = (current != end(limits))
				? int(current - begin(limits))
				: 0,
			.options = {
				u"Любого размера"_q,
				u"До 200 участников"_q,
				u"До 1 000 участников"_q,
				u"До 5 000 участников"_q,
				u"До 20 000 участников"_q,
			},
			.setter = [](int index) {
				Shade::SetDeletedGroupLimit(Shade::kDeletedGroupLimits[index]);
			},
			.keywords = { u"удалённые"_q, u"группы"_q, u"участники"_q },
		});
	}

	// Shade: notifications and the log of deleted and edited messages.
	ayu.addToggle({
		.id = u"shade/notifyDeleted"_q,
		.title = rpl::single(u"Уведомлять об удалённых сообщениях"_q),
		.getter = [] { return Shade::NotifyDeletedEnabled(); },
		.setter = [](bool enabled) {
			Shade::SetNotifyDeletedEnabled(enabled);
		},
	});
	ayu.addToggle({
		.id = u"shade/notifyEdited"_q,
		.title = rpl::single(u"Уведомлять об изменённых сообщениях"_q),
		.getter = [] { return Shade::NotifyEditedEnabled(); },
		.setter = [](bool enabled) {
			Shade::SetNotifyEditedEnabled(enabled);
		},
	});
	if (const auto controller = builder.controller()) {
		builder.addButton({
			.id = u"shade/messagesLog"_q,
			.title = rpl::single(u"Журнал удалений"_q),
			.st = &st::settingsButtonNoIcon,
			.onClick = [=] { Shade::ShowMessagesLog(controller); },
		});
	}

	ayu.addSectionDivider();

	ayu.addSettingToggle({
		.id = u"ayu/saveForBots"_q,
		.title = tr::ayu_MessageSavingSaveForBots(),
		.getter = &AyuSettings::saveForBots,
		.setter = &AyuSettings::setSaveForBots,
	});
}

void BuildOther(SectionBuilder &builder, AyuSectionBuilder &ayu) {
	builder.addSubsectionTitle(tr::ayu_MessageSavingOtherHeader());

	ayu.addSettingToggle({
		.id = u"ayu/localPremium"_q,
		.title = tr::ayu_LocalPremium(),
		.getter = &AyuSettings::localPremium,
		.setter = &AyuSettings::setLocalPremium,
	});
	ayu.addSettingToggle({
		.id = u"ayu/disableAds"_q,
		.title = tr::ayu_DisableAds(),
		.getter = &AyuSettings::disableAds,
		.setter = &AyuSettings::setDisableAds,
	});
}

const auto kMeta = BuildHelper({
	.id = AyuGhost::Id(),
	.parentId = AyuMain::Id(),
	.title = u"Shade"_q,
	.icon = &st::menuIconGroupReactions,
}, [](SectionBuilder &builder) {
	auto ayu = AyuSectionBuilder(builder);

	builder.addSkip();
	BuildGhostEssentials(builder);

	builder.addSkip();
	BuildSpyEssentials(builder, ayu);

	ayu.addSectionDivider();
	BuildOther(builder, ayu);
	ayu.addSectionDivider();
	builder.addSubsectionTitle(rpl::single(u"Входящие звонки по аккаунтам"_q));
	for (const auto &account : Core::App().domain().orderedAccounts()) {
		if (!account->sessionExists()) {
			continue;
		}
		const auto id = account->session().uniqueId();
		const auto user = account->session().user();
		const auto username = user->username();
		const auto label = user->name() + (username.isEmpty()
			? u" · ID %1"_q.arg(account->session().userId().bare)
			: u" · @"_q + username);
		ayu.addToggle({
			.id = u"shade/incomingCalls/"_q + QString::number(id),
			.title = rpl::single(QString(label)),
			.getter = [id] { return Shade::IncomingCallsEnabled(id); },
			.setter = [id](bool enabled) { Shade::SetIncomingCallsEnabled(id, enabled); },
		});
	}
	builder.addDividerText(rpl::single(u"Выключите аккаунт, чтобы не видеть и не слышать входящие звонки и приглашения в конференции на этом компьютере. На других устройствах звонки останутся включены."_q));
	ayu.addSectionDivider();
	BuildPerformance(builder, ayu);
	builder.addSkip();
});

} // namespace

rpl::producer<QString> AyuGhost::title() {
	return rpl::single(u"Shade"_q);
}

AyuGhost::AyuGhost(
		QWidget *parent,
		not_null<Window::SessionController*> controller)
: Section(parent, controller)
, _controller(controller) {
	setupContent();
}

void AyuGhost::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, kMeta.build);
	Ui::ResizeFitChild(this, content);
}

Type AyuGhostId() {
	return AyuGhost::Id();
}

} // namespace Settings
