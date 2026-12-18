/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "shade/shade_privacy.h"
#include "shade/shade_performance.h"
#include "shade/shade_messages_log.h"
#include "shade/shade_memory.h"
#include "ayu/data/ayu_database.h"

#include "shade/shade_messages_log_db.h"
#include "ayu/ui/message_history/history_section.h"
#include "ayu/utils/telegram_helpers.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/abstract_button.h"
#include "ui/boxes/calendar_box.h"
#include "ui/empty_userpic.h"
#include "ui/layers/box_content.h"
#include "ui/painter.h"
#include "ui/text/text_options.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/discrete_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/multi_select.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

namespace Shade {
namespace {

constexpr auto kPerPage = 50;
[[nodiscard]] int TextLines() {
	return Enabled(Feature::CompactLog) ? 1 : 3;
}

constexpr auto kSearchDelay = crl::time(300);

enum class Tab {
	Deleted,
	Edited,
};

[[nodiscard]] int UserpicSize() {
	return !Enabled(Feature::LogPictures) ? 0
		: style::ConvertScale(Enabled(Feature::CompactLog) ? 32 : 42);
}

[[nodiscard]] int RowPadding() {
	return style::ConvertScale(Enabled(Feature::CompactLog) ? 5 : 10);
}

[[nodiscard]] int UserpicSkip() {
	return Enabled(Feature::LogPictures) ? style::ConvertScale(12) : 0;
}

[[nodiscard]] int NameSkip() {
	return style::ConvertScale(2);
}

[[nodiscard]] PeerData *FindChat(
		not_null<Main::Session*> session,
		ID dialogId) {
	auto &data = session->data();
	if (dialogId > 0) {
		return data.peerLoaded(peerFromUser(UserId(BareId(dialogId))));
	}
	const auto bare = BareId(-dialogId);
	if (const auto channel = data.peerLoaded(
			peerFromChannel(ChannelId(bare)))) {
		return channel;
	}
	return data.peerLoaded(peerFromChat(ChatId(bare)));
}

// Authors are saved without the peer type.
[[nodiscard]] PeerData *FindAuthor(
		not_null<Main::Session*> session,
		ID fromId) {
	auto &data = session->data();
	const auto bare = BareId(fromId);
	if (const auto user = data.peerLoaded(peerFromUser(UserId(bare)))) {
		return user;
	} else if (const auto channel = data.peerLoaded(
			peerFromChannel(ChannelId(bare)))) {
		return channel;
	}
	return data.peerLoaded(peerFromChat(ChatId(bare)));
}

[[nodiscard]] QString FormatTime(int unixtime) {
	const auto dateTime = base::unixtime::parse(unixtime);
	const auto date = dateTime.date();
	const auto today = QDate::currentDate();
	return (date == today)
		? dateTime.toString(u"HH:mm"_q)
		: (date.year() == today.year())
		? dateTime.toString(u"dd.MM HH:mm"_q)
		: dateTime.toString(u"dd.MM.yy HH:mm"_q);
}

[[nodiscard]] QString OrMedia(const QString &text) {
	return text.isEmpty() ? u"[медиа]"_q : text;
}

class Row final : public Ui::AbstractButton {
public:
	Row(
		QWidget *parent,
		not_null<Main::Session*> session,
		Tab tab,
		const LogDb::Entry &entry);

	[[nodiscard]] PeerData *peer() const {
		return _peer;
	}
	[[nodiscard]] ID authorId() const {
		return _authorId;
	}
	[[nodiscard]] ID topicId() const {
		return _topicId;
	}
	[[nodiscard]] int messageId() const {
		return _messageId;
	}

	void setContextMenuCallback(Fn<void()> callback) {
		_contextMenuCallback = std::move(callback);
	}

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;
	void onStateChanged(State was, StateChangeSource source) override;

private:
	[[nodiscard]] int textLeft() const;
	[[nodiscard]] int textWidth(int outerWidth) const;

	const ID _authorId;
	const ID _topicId;
	const int _messageId;
	PeerData * const _peer = nullptr;
	Ui::PeerUserpicView _userpic;
	std::unique_ptr<Ui::EmptyUserpic> _emptyUserpic;
	Ui::Text::String _name;
	Ui::Text::String _text;
	const QString _time;
	const int _timeWidth = 0;
	Fn<void()> _contextMenuCallback;

};

Row::Row(
	QWidget *parent,
	not_null<Main::Session*> session,
	Tab tab,
	const LogDb::Entry &entry)
: AbstractButton(parent)
, _authorId(entry.fromId)
, _topicId(entry.topicId)
, _messageId(entry.messageId)
, _peer(FindChat(session, entry.dialogId))
, _time(FormatTime(entry.eventDate))
, _timeWidth(st::normalFont->width(_time)) {
	const auto name = _peer
		? _peer->name()
		: u"Чат %1"_q.arg(std::abs(entry.dialogId));
	_name.setText(st::semiboldTextStyle, name);
	if (_peer && Enabled(Feature::LogPictures)) {
		// LogBox repaints the rows when a userpic is downloaded.
		_peer->loadUserpic();
	} else if (Enabled(Feature::LogPictures)) {
		_emptyUserpic = std::make_unique<Ui::EmptyUserpic>(
			Ui::EmptyUserpic::UserpicColor(
				Ui::EmptyUserpic::ColorIndex(std::abs(entry.dialogId))),
			name);
	}

	auto text = TextWithEntities();
	const auto author = (entry.dialogId < 0 && entry.fromId)
		? FindAuthor(session, entry.fromId)
		: nullptr;
	if (author && author != _peer) {
		text.append(Ui::Text::Bold(author->name() + u": "_q));
	}
	const auto was = OrMedia(QString::fromStdString(entry.text));
	if (tab == Tab::Deleted) {
		text.append(was);
	} else {
		auto now = QString();
		if (entry.newerKnown) {
			now = QString::fromStdString(entry.newer);
		} else if (const auto item = _peer
				? session->data().message(_peer->id, MsgId(entry.messageId))
				: nullptr) {
			now = item->originalText().text;
		}
		if (now.isEmpty()) {
			text.append(Ui::Text::Bold(u"Было: "_q)).append(was);
		} else {
			text.append(was).append(u" → "_q).append(now);
		}
	}
	_text.setMarkedText(
		st::defaultTextStyle,
		text,
		Ui::ItemTextDefaultOptions());
}

int Row::textLeft() const {
	return st::boxRowPadding.left() + UserpicSize() + UserpicSkip();
}

int Row::textWidth(int outerWidth) const {
	return std::max(
		outerWidth - textLeft() - st::boxRowPadding.right(),
		1);
}

int Row::resizeGetHeight(int newWidth) {
	const auto lineHeight = st::defaultTextStyle.font->height;
	const auto textHeight = std::min(
		_text.countHeight(textWidth(newWidth)),
		TextLines() * lineHeight);
	const auto contentHeight = st::semiboldFont->height
		+ NameSkip()
		+ textHeight;
	return 2 * RowPadding() + std::max(UserpicSize(), contentHeight);
}

void Row::paintEvent(QPaintEvent *e) {
	auto p = Painter(this);
	if (isOver() || isDown()) {
		p.fillRect(e->rect(), st::windowBgOver);
	}
	const auto top = RowPadding();
	const auto left = st::boxRowPadding.left();
	if (_peer && UserpicSize()) {
		_peer->paintUserpicLeft(
			p,
			_userpic,
			left,
			top,
			width(),
			UserpicSize());
	} else if (_emptyUserpic && UserpicSize()) {
		_emptyUserpic->paintCircle(p, left, top, width(), UserpicSize());
	}

	const auto textLeft = this->textLeft();
	const auto available = textWidth(width());

	p.setFont(st::normalFont);
	p.setPen(st::windowSubTextFg);
	p.drawTextRight(
		st::boxRowPadding.right(),
		top,
		width(),
		_time,
		_timeWidth);

	p.setPen(st::windowBoldFg);
	_name.drawLeftElided(
		p,
		textLeft,
		top,
		std::max(available - _timeWidth - 2 * st::normalFont->spacew, 1),
		width());

	p.setPen(st::windowFg);
	_text.draw(p, {
		.position = QPoint(
			textLeft,
			top + st::semiboldFont->height + NameSkip()),
		.outerWidth = width(),
		.availableWidth = available,
		.palette = &st::defaultTextPalette,
		.elisionLines = TextLines(),
	});
}

void Row::contextMenuEvent(QContextMenuEvent *e) {
	if (_contextMenuCallback) {
		_contextMenuCallback();
	}
}

void Row::onStateChanged(State was, StateChangeSource source) {
	update();
}

class LogBox final : public Ui::BoxContent {
public:
	LogBox(
		QWidget*,
		not_null<Window::SessionController*> controller,
		PeerData *peer);
	~LogBox() override {
		if (_cancelled) {
			_cancelled->store(true);
		}
	}

protected:
	void prepare() override;
	void setInnerFocus() override;

private:
	void setupTop(not_null<Ui::VerticalLayout*> top);
	void setupContent(not_null<Ui::VerticalLayout*> content);
	void refreshFilters();
	void reload();
	void loadMore();
	void applyEntries(
		uint64 requestId,
		Tab tab,
		std::vector<LogDb::Entry> entries);
	void open(not_null<Row*> row);
	void showMenu(not_null<Row*> row);
	void chooseDate(bool start);

	const not_null<Window::SessionController*> _controller;
	const not_null<Main::Session*> _session;
	PeerData *_peer = nullptr;
	Tab _tab = Tab::Deleted;
	QString _search;
	QDate _since;
	ID _authorId = 0;
	QDate _until;
	const bool _fullText = Enabled(Feature::FullText);
	std::shared_ptr<LogDb::Search> _words;
	base::Timer _releaseSearch{ [this] { _words.reset(); } };
	const bool _paged = Enabled(Feature::PageLog);
	std::vector<ID> _pages = { 0 };
	ID _lastFakeId = 0;
	std::shared_ptr<std::atomic_bool> _cancelled;
	uint64 _requestId = 0;
	bool _loading = false;

	Ui::MultiSelect *_select = nullptr;
	Ui::SlideWrap<Ui::FlatLabel> *_filters = nullptr;
	Ui::SlideWrap<Ui::SettingsButton> *_previous = nullptr;
	Ui::VerticalLayout *_rows = nullptr;
	base::Timer _repaintTimer;
	Ui::SlideWrap<Ui::SettingsButton> *_more = nullptr;
	Ui::SlideWrap<Ui::FlatLabel> *_empty = nullptr;
	base::unique_qptr<Ui::PopupMenu> _menu;
	base::Timer _searchTimer;

};

LogBox::LogBox(
	QWidget*,
	not_null<Window::SessionController*> controller,
	PeerData *peer)
: _controller(controller)
, _session(&controller->session())
, _peer(peer)
, _searchTimer([=] { reload(); }) {
}

void LogBox::prepare() {
	Shade::TrimRequests() | rpl::on_next([=] {
		_releaseSearch.cancel();
		_words.reset();
	}, lifetime());
	setTitle(rpl::single(u"Журнал удалений"_q));
	addLeftButton(rpl::single(u"Период"_q), [=] {
		_menu = base::make_unique_q<Ui::PopupMenu>(this, st::popupMenuWithIcons);
		_menu->addAction(u"Начиная с даты…"_q, [=] { chooseDate(true); });
		_menu->addAction(u"По дату включительно…"_q, [=] { chooseDate(false); });
		_menu->popup(QCursor::pos());
	});
	addButton(tr::lng_close(), [=] { closeBox(); });

	const auto top = Ui::CreateChild<Ui::VerticalLayout>(this);
	setupTop(top);
	top->resizeToWidth(st::boxWideWidth);

	const auto content = setInnerWidget(
		object_ptr<Ui::VerticalLayout>(this),
		st::boxScroll,
		top->height());
	content->resizeToWidth(st::boxWideWidth);
	setupContent(content.data());

	top->heightValue(
	) | rpl::on_next([=](int height) {
		setInnerTopSkip(height);
	}, lifetime());
	setDimensions(st::boxWideWidth, st::boxMaxListHeight);

	refreshFilters();
	reload();
}

void LogBox::setInnerFocus() {
	_select->setInnerFocus();
}

void LogBox::setupTop(not_null<Ui::VerticalLayout*> top) {
	const auto tabs = top->add(
		object_ptr<Ui::SettingsSlider>(top, st::defaultTabsSlider));
	tabs->setSections({ u"Удалённые"_q, u"Изменённые"_q });
	tabs->setActiveSectionFast(0);
	tabs->sectionActivated(
	) | rpl::on_next([=](int section) {
		const auto tab = section ? Tab::Edited : Tab::Deleted;
		if (_tab != tab) {
			_tab = tab;
			reload();
		}
	}, tabs->lifetime());

	_select = top->add(object_ptr<Ui::MultiSelect>(
		top,
		st::defaultMultiSelect,
		rpl::single(_fullText ? u"Поиск по фразе"_q : u"Поиск по тексту"_q)));
	_select->setQueryChangedCallback([=](const QString &query) {
		const auto trimmed = query.trimmed();
		if (_search == trimmed) {
			return;
		}
		if (_cancelled) {
			_cancelled->store(true);
		}
		++_requestId;
		_loading = true;
		_search = trimmed;
		_searchTimer.callOnce(kSearchDelay);
	});
	_select->setCancelledCallback([=] {
		_select->clearQuery();
	});

	_filters = top->add(object_ptr<Ui::SlideWrap<Ui::FlatLabel>>(
		top,
		object_ptr<Ui::FlatLabel>(top, QString(), st::boxDividerLabel),
		st::defaultBoxDividerLabelPadding));
	_filters->entity()->setClickHandlerFilter([=](
			const ClickHandlerPtr &,
			Qt::MouseButton) {
		_peer = nullptr;
		_since = QDate();
		_authorId = 0;
		_until = QDate();
		refreshFilters();
		reload();
		return false;
	});
}

void LogBox::setupContent(not_null<Ui::VerticalLayout*> content) {
	_previous = content->add(object_ptr<Ui::SlideWrap<Ui::SettingsButton>>(
		content,
		object_ptr<Ui::SettingsButton>(
			content,
			rpl::single(u"К более новым записям"_q),
			st::defaultSettingsButton)));
	_previous->toggle(false, anim::type::instant);
	_previous->entity()->setClickedCallback([=] {
		if (!_loading && _pages.size() > 1) {
			_pages.pop_back();
			_lastFakeId = _pages.back();
			loadMore();
		}
	});
	_rows = content->add(object_ptr<Ui::VerticalLayout>(content));
	_more = content->add(object_ptr<Ui::SlideWrap<Ui::SettingsButton>>(
		content,
		object_ptr<Ui::SettingsButton>(
			content,
			rpl::single(_paged ? u"К более старым записям"_q : u"Показать ещё"_q),
			st::defaultSettingsButton)));
	_more->entity()->setClickedCallback([=] {
		if (!_loading) {
			if (_paged) {
				_pages.push_back(_lastFakeId);
			}
			loadMore();
		}
	});
	_repaintTimer.setCallback([=] {
		const auto visible = _rows->visibleRegion().boundingRect();
		if (visible.isEmpty()) {
			return;
		}
		for (auto i = 0, count = _rows->count(); i != count; ++i) {
			const auto row = _rows->widgetAt(i);
			if (row->y() > visible.bottom()) {
				break;
			}
			if (row->geometry().intersects(visible)) {
				row->update();
			}
		}
	});
	_session->downloaderTaskFinished(
	) | rpl::on_next([=] {
		if (Enabled(Feature::LogPictures) && !_repaintTimer.isActive()) {
			_repaintTimer.callOnce(50);
		}
	}, content->lifetime());
	_empty = content->add(object_ptr<Ui::SlideWrap<Ui::FlatLabel>>(
		content,
		object_ptr<Ui::FlatLabel>(content, QString(), st::boxDividerLabel),
		st::defaultBoxDividerLabelPadding));
}

void LogBox::refreshFilters() {
	auto parts = QStringList();
	if (_peer) {
		parts.push_back(u"чат «%1»"_q.arg(_peer->name()));
	}
	if (_authorId) {
		parts.push_back(u"автор %1"_q.arg(_authorId));
	}
	if (!_since.isNull()) {
		parts.push_back(u"с %1"_q.arg(_since.toString(u"dd.MM.yyyy"_q)));
	}
	if (!_until.isNull()) {
		parts.push_back(u"по %1"_q.arg(_until.toString(u"dd.MM.yyyy"_q)));
	}
	if (!parts.isEmpty()) {
		_filters->entity()->setMarkedText(TextWithEntities{
			u"Фильтр: "_q + parts.join(u", "_q) + u". "_q,
		}.append(Ui::Text::Link(u"Сбросить"_q)));
	}
	_filters->toggle(!parts.isEmpty(), anim::type::instant);
}

void LogBox::reload() {
	_searchTimer.cancel();
	_pages = { 0 };
	_previous->toggle(false, anim::type::instant);
	_more->toggle(false, anim::type::instant);
	_lastFakeId = 0;
	_loading = false; // The pending request is dropped by its id.
	_rows->clear();
	loadMore();
	scrollToY(0);
}

void LogBox::loadMore() {
	if (_loading) {
		return;
	}
	if (_cancelled) {
		_cancelled->store(true);
	}
	_cancelled = std::make_shared<std::atomic_bool>(false);
	if (_fullText && !_search.isEmpty()) {
		if (!_words) {
			_words = LogDb::NewSearch();
		}
		_releaseSearch.cancel();
	} else if (_words && !_releaseSearch.isActive()) {
		_releaseSearch.callOnce(30000);
	}
	const auto query = LogDb::Query{
		.userId = ID(_session->userId().bare & PeerId::kChatTypeMask),
		.dialogId = _peer ? getDialogIdFromPeer(_peer) : 0,
		.beforeFakeId = _lastFakeId,
		.authorId = _authorId,
		.sinceDate = _since.isNull() ? 0 : int(base::unixtime::serialize(_since.startOfDay())),
		.beforeDate = (_until.isNull()
			? 0
			: int(base::unixtime::serialize(
				_until.addDays(1).startOfDay()))),
		.search = _search.toStdString(),
		.limit = kPerPage + 1,
		.cancelled = _cancelled,
		.words = _search.isEmpty() ? nullptr : _words,
	};
	_loading = true;
	const auto requestId = ++_requestId;
	const auto tab = _tab;
	const auto weak = QPointer<LogBox>(this);

	// A search over millions of saved messages takes seconds, so the
	// database is read away from the main thread.
	AyuDatabase::scheduleRead([=] {
		if (query.cancelled->load()) return;
		auto entries = (tab == Tab::Deleted)
			? LogDb::Deleted(query)
			: LogDb::Edited(query);
		crl::on_main([=, entries = std::move(entries)]() mutable {
			if (const auto strong = weak.data()) {
				strong->applyEntries(requestId, tab, std::move(entries));
			}
		});
	});
}

void LogBox::applyEntries(
		uint64 requestId,
		Tab tab,
		std::vector<LogDb::Entry> entries) {
	if (requestId != _requestId) {
		return;
	}
	_loading = false;
	if (_words && !_search.isEmpty()) {
		_releaseSearch.callOnce(180000);
	}
	const auto more = (entries.size() > kPerPage);
	if (more) {
		entries.pop_back();
	}
	if (_paged) {
		_rows->clear();
		_previous->toggle(_pages.size() > 1, anim::type::instant);
		scrollToY(0);
	}
	for (const auto &entry : entries) {
		const auto row = _rows->add(
			object_ptr<Row>(_rows, _session, tab, entry));
		row->setClickedCallback([=] {
			open(row);
		});
		row->setContextMenuCallback([=] {
			showMenu(row);
		});
		_lastFakeId = entry.fakeId;
	}
	_more->toggle(more, anim::type::instant);

	const auto empty = !_rows->count();
	if (empty) {
		const auto filtered = _peer || _authorId || !_since.isNull()
			|| !_until.isNull()
			|| !_search.isEmpty();
		_empty->entity()->setText(filtered
			? u"Ничего не найдено."_q
			: (tab == Tab::Deleted)
			? (u"Здесь появятся сообщения, которые удалят в ваших "
				"чатах, пока Shade запущен. Для этого в настройках "
				"Shade должно быть включено сохранение удалённых "
				"сообщений."_q)
			: (u"Здесь появятся сообщения, которые собеседники "
				"изменят, пока Shade запущен. Для этого в настройках "
				"Shade должно быть включено сохранение истории "
				"изменений."_q));
	}
	_empty->toggle(empty, anim::type::instant);
}

void LogBox::open(not_null<Row*> row) {
	const auto peer = row->peer();
	if (!peer) {
		_controller->showToast(
			u"Этот чат не загружен, откройте его из списка чатов."_q);
		return;
	}
	const auto controller = _controller;
	const auto session = _session;
	const auto topicId = row->topicId();
	const auto messageId = row->messageId();
	const auto deleted = (_tab == Tab::Deleted);
	closeBox();

	if (deleted) {
		controller->showSection(
			std::make_shared<MessageHistory::SectionMemento>(
				peer,
				FullMsgId(),
				topicId));
	} else if (const auto item = session->data().message(
			peer->id,
			MsgId(messageId))) {
		controller->showSection(
			std::make_shared<MessageHistory::SectionMemento>(
				peer,
				item->fullId(),
				0));
	} else {
		controller->showPeerHistory(
			peer,
			Window::SectionShow::Way::ClearStack,
			MsgId(messageId));
	}
}

void LogBox::showMenu(not_null<Row*> row) {
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuWithIcons);
	_menu->addAction(u"Открыть"_q, [=] {
		open(row);
	}, &st::menuIconShowInChat);
	if (const auto author = row->authorId(); author && author != _authorId) {
		_menu->addAction(u"Только этот автор"_q, [=] {
			_authorId = author;
			refreshFilters();
			reload();
		});
	}
	if (const auto peer = row->peer(); peer && peer != _peer) {
		_menu->addAction(u"Только этот чат"_q, [=] {
			_peer = peer;
			refreshFilters();
			reload();
		}, &st::menuIconSearch);
	}
	_menu->popup(QCursor::pos());
}

void LogBox::chooseDate(bool start) {
	const auto today = QDate::currentDate();
	const auto value = start ? _since : _until;
	const auto highlighted = value.isNull() ? today : value;
	_controller->show(Box<Ui::CalendarBox>(Ui::CalendarBoxArgs{
		.month = highlighted,
		.highlighted = highlighted,
		.callback = crl::guard(this, [=](QDate date, Fn<void()> close) {
			(start ? _since : _until) = date;
			if (!_since.isNull() && !_until.isNull() && _since > _until) {
				std::swap(_since, _until);
			}
			refreshFilters();
			reload();
			close();
		}),
		.minDate = QDate(2013, 8, 1),
		.maxDate = today,
	}));
}

} // namespace

void ShowMessagesLog(
		not_null<Window::SessionController*> controller,
		PeerData *peer) {
	const auto guard = base::make_weak(controller);
	if (!Privacy::Authorize() || !guard) return;
	controller->show(Box<LogBox>(controller, peer));
}

} // namespace Shade
