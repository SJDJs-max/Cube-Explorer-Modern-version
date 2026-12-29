#pragma once
#include "main_window.hpp"
#include <QTcpSocket>

// Functions of the original program added after the first migration: symmetry
// editor, turn metrics, oriented centers, web server and saved settings.
template <class Check, class Shot> void checkOriginalFeatures(MainWindow &window, Check check, Shot shot) {
    const auto waitFor = [](const std::function<bool()> &done, int milliseconds = 30000) {
        QElapsedTimer clock;
        clock.start();
        while (!done() && clock.elapsed() < milliseconds)
            QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20);
        return done();
    };
    // Answers the next modal question or warning.
    const auto dismiss = [&window](QMessageBox::StandardButton button) {
        QTimer::singleShot(60, &window, [button] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                if (auto *answer = box->button(button))
                    answer->click();
        });
    };
    const auto action = [&window, check](const char *name) {
        auto *found = window.findChild<QAction *>(name);
        check(found != nullptr, name);
        return found;
    };
    const auto idle = [&window] {
        return std::none_of(window.rows().begin(), window.rows().end(), [](auto *row) { return row->busy(); });
    };
    const auto clear = [&window] { window.discardRows(); };
    const QTemporaryDir files;

    // ---- Symmetry editor ----
    clear();
    action("symmetryEditorMenuAction")->trigger();
    auto *editor = window.symmetryEditor();
    check(editor && editor->isVisible(), "Symmetry editor did not open");
    check(!editor->findChild<QToolButton *>("symmetry13")->icon().pixmap(37).isNull(), "Symmetry pictures are missing");
    auto *types = editor->findChild<QComboBox *>("symmetryType");
    check(types->count() == 33, "Symmetry editor must offer the 33 original types");
    types->setCurrentIndex(0);
    Q_EMIT types->activated(0);
    check(editor->constraint().symmetries == (std::uint64_t{1} << 48) - 1, "Type Oh must select every symmetry");
    for (int n = 3; n <= 6; ++n)
        editor->findChild<QCheckBox *>(QString("symmetryColors%1").arg(n))->setChecked(true);
    shot("-symmetry-editor", editor);
    auto *start = editor->findChild<QPushButton *>("symmetryStart");
    start->click();
    check(waitFor([&] { return !editor->busy(); }), "Symmetry search did not finish");
    check(waitFor([&] { return window.rows().size() == 4; }), "Exactly four cubes have full cube symmetry");
    for (auto *row : window.rows())
        check(symmetry_mask(completeCube(row->input()).cubies) == (std::uint64_t{1} << 48) - 1, "Listed cube lacks the symmetry");
    editor->findChild<QPushButton *>("symmetryClear")->click();
    check(editor->constraint() == SymmetryConstraint{}, "Clear must remove all symmetries");
    editor->findChild<QToolButton *>("symmetry2")->click();
    check(editor->constraint().symmetries == 85, "A quarter rotation implies its powers");
    editor->findChild<QToolButton *>("symmetry2")->click();
    check(editor->constraint() == SymmetryConstraint{}, "An implied symmetry cannot be removed alone");
    auto *subgroups = editor->findChild<QComboBox *>("antisymmetrySubgroup");
    types->setCurrentIndex(7);
    Q_EMIT types->activated(7);
    check(subgroups->count() == 8, "D4h has seven subgroups of index two");
    subgroups->setCurrentIndex(1);
    Q_EMIT subgroups->activated(1);
    check(editor->constraint().symmetries == 21845 && editor->constraint().antisymmetries == (65535 & ~21845),
          "Antisymmetry must be the rest of the group");
    editor->close();

    // ---- Turn metrics ----
    clear();
    auto *slices = action("sliceMovesAction"), *quarters = action("quarterTurnsAction");
    auto *row = window.addOrdinary(pattern_from_cube(cube::apply(CubeState{}, parse_moves("R L' F"))), false);
    dismiss(QMessageBox::Ok);
    slices->trigger();
    check(window.metric() == TurnMetric::Face && !slices->isChecked(), "Metric changed although the main window has cubes");
    clear();
    slices->trigger();
    check(window.metric() == TurnMetric::FaceSlice, "Slice moves were not enabled");
    row = window.addOrdinary(pattern_from_cube(cube::apply(CubeState{}, parse_moves("R L' F"))), false);
    row->setOptimal(true);
    row->findChild<QToolButton *>("resultRun")->click();
    check(waitFor([&] { return idle() && row->result(); }), "Slice-turn optimal search did not finish");
    check(row->result()->turns == 2 && row->result()->optimalityProven && row->lengthText(*row->result()) == "(2s*)",
          "R L' F takes two moves with slices");
    row->conjugateInput(17);
    row->invertInput();
    check(row->result()->turns == 2, "Transforming a slice solution changed its length");
    for (int i = 0; i < 2; ++i) {
        row->findChild<QToolButton *>("resultDirection")->click();
        check(row->result().has_value(), "Slice generator failed its replay");
    }
    const auto slicePath = files.filePath("slices.cex");
    window.savePath(slicePath);
    const auto textPath = files.filePath("slices.txt");
    window.savePath(textPath, true);
    {
        QFile text(textPath);
        check(text.open(QIODevice::ReadOnly) && text.readAll().contains("(2s*)"), "Saved text lost the metric");
    }
    clear();
    slices->trigger();
    quarters->trigger();
    check(window.metric() == TurnMetric::Quarter, "Quarter-turn metric was not enabled");
    row = window.addOrdinary(pattern_from_cube(cube::apply(CubeState{}, parse_moves("R2 U"))), false);
    row->setOptimal(true);
    row->findChild<QToolButton *>("resultRun")->click();
    check(waitFor([&] { return idle() && row->result(); }) && row->result()->turns == 3, "R2 U takes three quarter turns");
    clear();
    quarters->trigger();
    check(window.metric() == TurnMetric::Face, "Metric did not return to face turns");
    window.loadPath(slicePath);
    check(window.metric() == TurnMetric::FaceSlice && window.rows().size() == 1 && window.rows()[0]->result() &&
              window.rows()[0]->result()->turns == 2,
          "Workspace did not restore its metric");
    window.loadPath(textPath);
    check(window.rows().size() == 1 && window.rows()[0]->result()->turns == 2, "Slice maneuver text did not load");
    clear();
    slices->trigger();

    // ---- A maneuver that ends in another holding ----
    {
        QFile text(files.filePath("turned.txt"));
        check(text.open(QIODevice::WriteOnly) && text.write("x R U r (3f)   //turned\r\n") > 0, "Test file");
    }
    window.loadPath(files.filePath("turned.txt"));
    row = window.rows().at(0);
    for (int i = 0; i < 2; ++i) {
        row->findChild<QToolButton *>("resultDirection")->click();
        check(row->result().has_value(), "Turned maneuver cannot be shown in both directions");
    }
    row->invertInput();
    check(row->result().has_value(), "Turned maneuver cannot be inverted");
    for (std::uint8_t frame = 0; frame < 24; ++frame) {
        clear();
        CubeState held;
        held.frame = frame;
        const auto input = pattern_from_cube(cube::apply(held, parse_moves("R U")));
        row = window.addOrdinary(input, false);
        bool refused = false;
        try {
            window.savePath(files.filePath("held.txt"), true);
        } catch (const std::invalid_argument &) {
            refused = true;
        }
        check(refused == (frame != 0), "Facelet text must refuse a holding it cannot keep");
        row->findChild<QToolButton *>("resultRun")->click();
        check(waitFor([&] { return idle() && row->result(); }), "Turned cube was not solved");
        window.savePath(files.filePath("held.txt"), true);
        window.loadPath(files.filePath("held.txt"));
        check(window.rows().size() == 1 && window.rows()[0]->input() == input, "Maneuver text lost the holding");
    }

    // ---- Looking for the next solution of a proved optimum ----
    clear();
    row = window.addOrdinary(pattern_from_cube(cube::apply(CubeState{}, parse_moves("R U2 F L2 D B' R2 F' D2 L U B2 R' F2"))), false);
    auto *runButton = row->findChild<QToolButton *>("resultRun");
    runButton->click();
    check(waitFor([&] { return idle() && row->result(); }), "Two-phase solution missing");
    row->setOptimal(true);
    runButton->click();
    check(waitFor([&] { return idle() && row->result(); }) && row->result()->optimalityProven, "Optimum missing");
    const auto optimum = row->result()->moves;
    for (int delay : {0, 5, 20}) { // stopped before, while and after the bounds are set up
        row->start({}, {});
        QTimer::singleShot(delay, row, [row] { row->stop(); });
        check(waitFor(idle), "Stopped search did not end");
        check(row->result() && row->result()->turns == static_cast<int>(optimum.size()),
              "Stopping the search for the next solution lost the optimum");
    }
    clear();
    row = window.addOrdinary(pattern_from_cube(cube::apply(CubeState{}, parse_moves("R U2 F"))), false);
    row->setOptimal(true);
    row->findChild<QToolButton *>("resultRun")->click();
    check(waitFor([&] { return idle() && row->result(); }), "Optimum missing");
    const auto stored = row->result()->moves;
    window.savePath(files.filePath("next.cex"));
    window.loadPath(files.filePath("next.cex"));
    row = window.rows().at(0);
    row->start({}, {});
    check(waitFor(idle) && row->result() && row->result()->moves != stored,
          "The next solution repeats the one from the file");

    // ---- Maneuver files as other programs write them ----
    const QString names = "R U (2f)   //魔方\r\nM2 (1s)   //x\r\n";
    QByteArray utf16("\xFF\xFE", 2);
    utf16 += QByteArray(reinterpret_cast<const char *>(names.utf16()), names.size() * 2);
    for (const auto &bytes : {names.toUtf8(), "\xEF\xBB\xBF" + names.toUtf8(), utf16}) {
        QFile text(files.filePath("foreign.txt"));
        check(text.open(QIODevice::WriteOnly) && text.write(bytes) == bytes.size(), "Test file");
        text.close();
        window.loadPath(files.filePath("foreign.txt"));
        check(window.rows().size() == 2 && window.rows()[0]->patternName() == "魔方", "Text encoding was not recognized");
    }

    // ---- A new cube while the formula window searches another one ----
    const auto other = pattern_from_cube(cube::apply(CubeState{}, parse_moves("F R U R'")));
    auto *searching = window.openFormula(pattern_from_cube(cube::apply(CubeState{}, parse_moves("R U F D L B2 R' U2"))), false);
    searching->startSearch();
    dismiss(QMessageBox::No);
    check(window.openFormula(other, false) == nullptr && searching->busy(), "A running search was dropped without consent");
    dismiss(QMessageBox::Yes);
    auto *replaced = window.openFormula(other, false);
    check(replaced && !replaced->busy() && replaced->shows(other, false), "The formula window kept the previous cube");
    replaced->setKeepBottom(true);
    check(replaced->request().require_d_on_d && replaced->request().pre_rotation == PatternPreRotation::None,
          "Cross must keep its color at the bottom without a pre-rotation too");
    replaced->close();

    // ---- A solved cube in maneuver text ----
    clear();
    row = window.addOrdinary(pattern_from_cube(CubeState{}), false);
    row->findChild<QToolButton *>("resultRun")->click();
    check(waitFor([&] { return idle() && row->result(); }), "Solved cube has no solution");
    window.savePath(files.filePath("solved.txt"), true);
    window.loadPath(files.filePath("solved.txt"));
    check(window.rows().size() == 1 && window.rows()[0]->result(), "Maneuver text lost a solved cube");

    // ---- Oriented centers ----
    clear();
    const auto twisted = cube::apply(CubeState{}, parse_moves("R U2 F' D L2 B U' R2"));
    row = window.addOrdinary(pattern_from_cube(twisted, true), false);
    row->findChild<QToolButton *>("resultRun")->click();
    check(waitFor([&] { return idle() && row->result(); }), "Cube with oriented centers was not solved");
    check(is_solved(cube::apply(twisted, row->result()->moves), true), "Solution leaves centers twisted");
    row->conjugateInput(1);
    check(row->result().has_value(), "Reflected cube with centers lost its solution");
    const auto centerPath = files.filePath("centers.cex");
    window.savePath(centerPath);
    window.loadPath(centerPath);
    check(window.rows().size() == 1 && centersOriented(window.rows()[0]->input()) && !window.rows()[0]->isFormula() &&
              window.rows()[0]->result(),
          "Workspace lost the oriented centers");

    // ---- Web server ----
    clear();
    quint16 port = 0;
    {
        QTcpServer probe;
        check(probe.listen(QHostAddress::LocalHost), "No free port");
        port = probe.serverPort();
    }
    check(window.enableWebServer(port), "Web server did not start");
    const auto request = [&](const QByteArray &target, const QByteArray &headers = {}) {
        QTcpSocket client;
        client.connectToHost(QHostAddress::LocalHost, port);
        QByteArray answer;
        check(waitFor([&] { return client.state() == QAbstractSocket::ConnectedState; }), "Cannot connect to the web server");
        client.write("GET " + target + " HTTP/1.1\r\nHost: localhost\r\n" + headers + "\r\n");
        check(waitFor([&] {
                  answer += client.readAll();
                  return client.state() == QAbstractSocket::UnconnectedState;
              }),
              "Web server did not answer");
        answer += client.readAll();
        const auto from = answer.indexOf("<BODY>") + 6;
        return answer.mid(from, answer.indexOf("</BODY>") - from).trimmed();
    };
    check(request("/?getLast") == "Buffer is empty!", "Empty main window must be reported");
    const auto scrambled = cube::apply(CubeState{}, parse_moves("F R U' B2 L D"));
    const auto facelets = QByteArray::fromStdString(format_facelets(to_facelets(scrambled)));
    const auto answer = request("/?" + facelets.toLower());
    check(!answer.isEmpty() && is_solved(cube::apply(scrambled, parse_moves(answer.toStdString()))),
          "The address did not return a solving maneuver");
    check(window.rows().size() == 1 && window.rawFacelets() == facelets.toStdString(), "The cube must appear in the program");
    check(request("/?getLast") == answer, "getLast must repeat the maneuver");
    check(request("/?UUU").contains("cannot be solved"), "Incomplete cube was accepted");
    check(request("/").contains("invalid request") && request("/?scanU").contains("not available"), "Wrong answer to other requests");
    check(request("/?clear", "Sec-Fetch-Site: cross-site\r\n").contains("forbidden") && window.rows().size() == 1,
          "Another web site could empty the main window");
    QMenu open(&window);
    open.addAction("row menu");
    open.popup(window.pos());
    check(request("/?clear", "Sec-Fetch-Site: none\r\n").contains("busy") && window.rows().size() == 1,
          "clear deleted the row of an open menu");
    open.close();
    check(request("/?clear", "Sec-Fetch-Site: none\r\n") == "Done!" && window.rows().empty(), "clear did not empty the main window");
    window.disableWebServer();

    // ---- Every menu entry, in both languages ----
    int triggered = 0, dialogs = 0;
    QTimer closer;
    const auto chinese = [](QWidget *root) {
        static const QRegularExpression han("[\\x{4e00}-\\x{9fff}]");
        QStringList found;
        auto widgets = root->findChildren<QWidget *>();
        widgets.prepend(root);
        for (auto *widget : widgets) {
            QStringList texts{widget->toolTip(), widget->windowTitle()};
            for (const char *name : {"text", "title", "placeholderText", "plainText", "specialValueText"})
                texts << widget->property(name).toString();
            if (auto *box = qobject_cast<QComboBox *>(widget))
                for (int i = 0; i < box->count(); ++i)
                    texts << box->itemText(i);
            for (const auto &text : texts)
                // The language switch names the other language on purpose.
                if (text.contains(han) && widget->objectName() != "langToggle" && widget->objectName() != "formulaCopyToast" && !text.contains("云起Arrebol"))
                    found << text.left(60);
        }
        return found;
    };
    QStringList untranslated;
    QObject::connect(&closer, &QTimer::timeout, &window, [&] {
        if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
            ++dialogs;
            if (window.english())
                untranslated << chinese(dialog);
            dialog->reject();
        }
    });
    closer.start(30);
    // These leave the program: exit, printers, the browser and other editors.
    const QStringList outside = {"退出", "打印设置", "打印全部魔方", "打印选中魔方", "使用说明", "MCP 接口配置"};
    for (const bool english : {false, true}) {
        window.setEnglish(false);
        std::vector<QMenu *> menus;
        for (auto *top : window.menuBar()->actions())
            menus.push_back(top->menu());
        for (std::size_t i = 0; i < menus.size(); ++i) {
            for (auto *entry : menus[i]->actions()) {
                if (entry->menu()) {
                    if (std::find(menus.begin(), menus.end(), entry->menu()) == menus.end())
                        menus.push_back(entry->menu());
                    continue;
                }
                const auto name = entry->text();
                if (entry->isSeparator() || std::any_of(outside.begin(), outside.end(), [&](const QString &o) { return name.startsWith(o); }))
                    continue;
                window.discardRows();
                auto *selected = window.addOrdinary(pattern_from_cube(cube::apply(CubeState{}, parse_moves("R U"))), false);
                selected->setSelected(true);
                window.setEnglish(english);
                Q_EMIT menus[i]->aboutToShow();
                check(!entry->text().isEmpty(), "Menu entry without text");
                const bool toggles = entry->isCheckable();
                entry->trigger();
                QCoreApplication::processEvents();
                if (toggles && entry->isEnabled())
                    entry->trigger();
                if (english)
                    for (auto *top : QApplication::topLevelWidgets())
                        if (top->isVisible())
                            untranslated << chinese(top);
                window.setEnglish(false);
                ++triggered;
            }
        }
    }
    closer.stop();
    for (auto *open : window.findChildren<QDialog *>())
        open->close();
    check(triggered >= 90 && dialogs >= 20, "Menu walk did not reach the menus");
    // Texts produced by searches must follow a later change of language too.
    window.discardRows();
    row = window.addOrdinary(pattern_from_cube(cube::apply(CubeState{}, parse_moves("R U F"))), false);
    row->setOptimal(true);
    row->findChild<QToolButton *>("resultRun")->click();
    check(waitFor([&] { return idle() && row->result(); }), "Search for the language check did not finish");
    auto *panel = window.openFormula(pattern_from_cube(cube::apply(CubeState{}, parse_moves("R U"))), false);
    panel->smokeConfigure(pattern_from_cube(cube::apply(CubeState{}, parse_moves("R U"))), 3);
    panel->findChild<QPushButton *>("formulaStart")->click();
    check(waitFor([&] { return !panel->busy(); }), "Formula search for the language check did not finish");
    auto *output = panel->findChild<QPlainTextEdit *>("formulaOutput");
    const auto before = output->toPlainText();
    window.setEnglish(true);
    check(output->toPlainText().contains("Searching depth 2") && output->toPlainText().contains("Computation finished"),
          "Formula output did not follow the language");
    untranslated << chinese(&window) << chinese(panel);
    untranslated.removeDuplicates();
    check(untranslated.isEmpty(), ("Chinese text in the English interface: " + untranslated.join(" | ")).toUtf8().constData());
    window.setEnglish(false);
    check(output->toPlainText() == before, "Formula output changed after switching the language back");
    panel->close();
    waitFor(idle, 5000);
    window.discardRows();
    window.setView(0);
    window.setDark(false);
    check(window.metric() == TurnMetric::Face && window.leftVisible(), "Menu walk left another state");
    window.restore(pattern_from_cube(CubeState{}));
    window.addOrdinary(pattern_from_cube(CubeState{}), false);
}

inline void runUiSmoke(MainWindow &window, QApplication &app, const QString &screenshot, const QString &log) {
    auto checks = std::make_shared<int>(0);
    auto stage = std::make_shared<int>(0);
    auto attempts = std::make_shared<int>(0);
    auto fail = [&app, log](QString message) {
        if (!log.isEmpty()) {
            QFile file(log);
            if (file.open(QIODevice::WriteOnly))
                file.write(("FAIL: " + message + "\n").toUtf8());
        }
        app.exit(2);
    };
    auto check = [checks](bool condition, const char *message) {
        ++*checks;
        if (!condition)
            throw std::runtime_error(message);
    };
    auto shot = [&window, screenshot](const QString &suffix, QWidget *target = nullptr) {
        if (screenshot.isEmpty())
            return;
        QEventLoop settle;
        QTimer::singleShot(35, &settle, &QEventLoop::quit);
        settle.exec();
        const auto file = QFileInfo(screenshot);
        QDir().mkpath(file.absolutePath());
        if (!(target ? target : &window)
                 ->grab()
                 .save(file.absolutePath() + "/" + file.completeBaseName() + suffix + ".png"))
            throw std::runtime_error("Screenshot write failed");
    };
    auto click = [](QWidget *widget, Qt::MouseButton button,
                    Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        const QPointF local = widget->rect().center();
        const QPointF global = widget->mapToGlobal(local.toPoint());
        QMouseEvent down(QEvent::MouseButtonPress, local, global, button, button, modifiers);
        QApplication::sendEvent(widget, &down);
        QMouseEvent up(QEvent::MouseButtonRelease, local, global, button, Qt::NoButton, modifiers);
        QApplication::sendEvent(widget, &up);
    };
    try {
        check(!window.leftVisible(), "Left pane must start hidden");
        check(window.findChildren<QTabWidget *>().empty(), "Sticker editor must have no editor tabs");
        check(window.findChildren<QProgressBar *>().empty(),
              "Main window must have no decorative progress bar");
        check(window.findChild<QAction *>("lsllBatchAction") == nullptr, "LSLL action must be removed");
        check(window.findChild<QAction *>("xcrossMenuAction") != nullptr, "Cross quick solver action missing");
        check(window.findChild<QAction *>("patternEditorMenuAction") != nullptr, "Pattern editor action missing");
        check(window.statusBar() && window.statusBar()->isVisible(), "Status bar must be visible");
        const std::array<QColor, 7> defaults = {QColor(255, 255, 255), QColor(238, 0, 0),   QColor(0, 216, 0),
                                                QColor(254, 254, 0),   QColor(255, 161, 0), QColor(0, 0, 242),
                                                QColor(128, 128, 128)};
        check(window.canvas()->colors() == defaults, "User RGB palette defaults differ");
        check(!window.windowIcon().pixmap(32).isNull(), "Original cube icon must be embedded and usable");
        auto *theme = window.findChild<QToolButton *>("themeToggle");
        QAction *night = nullptr, *color = nullptr;
        for (auto *action : window.findChildren<QAction *>()) {
            if (action->text() == "夜晚模式")
                night = action;
            if (action->text() == "自定义选中颜色")
                color = action;
        }
        check(theme && night && color, "Theme shortcut, menu or color option missing");
        auto *toggleMainAction = window.findChild<QAction *>("toggleMainWindowAction");
        check(toggleMainAction && toggleMainAction->text() == "展开主窗口",
              "Collapsed main window must display '展开主窗口' in Options menu");
        theme->click();
        check(window.dark() && night->isChecked(), "Theme shortcut must update menu state");
        night->trigger();
        check(!window.dark() && !night->isChecked(), "Menu theme must update shortcut state");
        {
            ModeChoiceDialog choice(1, &window);
            choice.show();
            QCoreApplication::processEvents();
            const auto titles = choice.findChildren<QLabel *>("methodTitle");
            const auto descriptions = choice.findChildren<QLabel *>("methodDescription");
            check(titles.size() == 2 && descriptions.size() == 2,
                  "Mode cards need distinct titles and descriptions");
            check(titles[0]->font().bold() &&
                      titles[0]->font().pixelSize() > descriptions[0]->font().pixelSize(),
                  "Mode title must be bold and larger than explanatory text");
            check(titles[0]->height() >= titles[0]->fontMetrics().height() &&
                      descriptions[0]->height() >= descriptions[0]->fontMetrics().height() * 2,
                  "Mode card titles and two-line explanation must be fully visible");
            check(descriptions[0]->parentWidget()->rect().contains(descriptions[0]->geometry()),
                  "Mode explanation must remain inside the card");
            shot("-method-choice", &choice);
            choice.findChild<QPushButton *>("methodChoice2")->click();
            check(choice.result() == 2, "Method card click did not select formula mode");
        }
        bool translatedColor = false;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QColorDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            QStringList labels;
            for (auto *label : dialog->findChildren<QLabel *>())
                labels << label->text();
            translatedColor =
                labels.contains("红色：") && labels.contains("绿色：") && labels.contains("蓝色：");
            shot("-color-picker", dialog);
            dialog->reject();
        });
        color->trigger();
        check(translatedColor, "Actual Options color dialog RGB labels must be Chinese");
        auto settle = [] {
            QEventLoop loop;
            QTimer::singleShot(80, &loop, &QEventLoop::quit);
            loop.exec();
        };
        for (const auto size : {QSize(390, 550), QSize(765, 1095), QSize(510, 730)}) {
            window.resize(size);
            settle();
            auto *input = window.findChild<QLineEdit *>("formulaInput");
            check(window.rect().contains(QRect(input->mapTo(&window, QPoint()), input->size())),
                  "Formula input clipped during proportional resizing");
            auto *group = window.findChild<QGroupBox *>("formulaInputGroup");
            check(window.centralWidget()->height() -
                          group->mapTo(window.centralWidget(), group->rect().bottomRight()).y() <=
                      18,
                  "Unused bottom strip below formula input must be removed");
            const auto polygon = window.canvas()->stickerPolygon(22).boundingRect();
            check(std::abs(polygon.width() - polygon.height()) < 1, "Sticker square stretched during resize");
            shot(QString("-scale-%1").arg(size.width()));
        }
        shot("-initial-day");
        window.setDark(true);
        shot("-initial-night");
        check(window.dark(), "Theme did not switch");
        window.setDark(false);
        const auto solved = pattern_from_cube(CubeState{});
        QAction *centerSwitch = nullptr;
        for (auto *action : window.findChildren<QAction *>())
            if (action->text() == "使用中心方向约束")
                centerSwitch = action;
        check(centerSwitch != nullptr, "Original center-orientation option missing");
        const auto centerCube = cube::apply(CubeState{}, parse_moves("R U"));
        window.restore(pattern_from_cube(centerCube, true));
        QMetaObject::invokeMethod(centerSwitch->parent(), "aboutToShow", Qt::DirectConnection);
        check(centerSwitch->isChecked(), "Center menu state must follow actual editor constraints");
        centerSwitch->trigger();
        check(std::all_of(window.centerOrientations().begin(), window.centerOrientations().end(),
                          [](int n) { return n == -1; }),
              "Turning centers off must disable constraints");
        window.applyFormula("F");
        centerSwitch->trigger();
        check(
            window.centerOrientations() ==
                pattern_from_cube(cube::apply(centerCube, parse_moves("F")), true).center_ori,
            "Re-enabling center constraints must retain their real directions, including intervening turns");
        const auto remembered = window.centerOrientations();
        centerSwitch->trigger();
        const auto centerPath = QString::fromUtf8(CUBE_PROJECT_ROOT) + "/temp/ui-v4-centers.cex";
        window.savePath(centerPath);
        window.restore(solved);
        window.loadPath(centerPath);
        centerSwitch->trigger();
        check(window.centerOrientations() == remembered,
              "Workspace must preserve disabled center directions");
        {
            QFile file(centerPath);
            check(file.open(QIODevice::ReadOnly), "Center workspace fixture open failed");
            auto data = QJsonDocument::fromJson(file.readAll()).object();
            file.close();
            data.remove("remembered_centers");
            data["editor"] = qstr(format_facelets(solved_facelets()));
            check(file.open(QIODevice::WriteOnly), "Legacy center fixture write failed");
            file.write(QJsonDocument(data).toJson());
            file.close();
            window.loadPath(centerPath);
            QMetaObject::invokeMethod(centerSwitch->parent(), "aboutToShow", Qt::DirectConnection);
            centerSwitch->trigger();
            check(std::all_of(window.centerOrientations().begin(), window.centerOrientations().end(),
                              [](int n) { return n == 0; }),
                  "Old workspace must not inherit another cube's hidden center directions");
        }
        window.restore(solved);
        window.setAutoFix(false);
        window.editSticker(13, Qt::LeftButton, Qt::NoModifier);
        check(window.brush() == 'R', "Center left click must pick color");
        window.editSticker(0, Qt::LeftButton, Qt::ControlModifier);
        check(window.rawFacelets()[0] == '1', "Ctrl paint must use an orientation marker in the brush color");
        window.editSticker(4, Qt::LeftButton, Qt::NoModifier);
        window.editSticker(2, Qt::LeftButton, Qt::ControlModifier);
        check(window.rawFacelets()[2] == '0', "Ctrl paint must follow the selected brush color");
        window.editSticker(13, Qt::LeftButton, Qt::NoModifier);
        window.editSticker(1, Qt::LeftButton, Qt::ShiftModifier | Qt::ControlModifier);
        check(window.rawFacelets()[1] == 'r', "Shift must take priority over Ctrl");
        const auto before = window.rawFacelets();
        window.editSticker(9, Qt::RightButton, Qt::NoModifier);
        int delta = 0;
        for (int i = 0; i < 54; ++i)
            delta += before[i] != window.rawFacelets()[i];
        check(delta == 1 && window.rawFacelets()[9] == '?', "Right click must clear one sticker only");
        window.editSticker(10, Qt::MiddleButton, Qt::NoModifier);
        check(window.rawFacelets()[10] == '?', "Middle click must clear one sticker");
        window.restore(solved);
        window.editSticker(4, Qt::LeftButton, Qt::NoModifier);
        window.setAutoFix(true);
        window.editSticker(0, Qt::LeftButton, Qt::ShiftModifier);
        const auto marked = window.pattern();
        check(std::any_of(marked.co.begin(), marked.co.end(), [](int x) { return x < 0; }),
              "Shift AutoFix did not propagate cubie mark");
        window.restore(solved);
        std::vector<MoveButton *> buttons;
        for (auto *b : window.findChildren<QPushButton *>())
            if (auto *move = dynamic_cast<MoveButton *>(b))
                buttons.push_back(move);
        check(buttons.size() == 18, "18 original-layout move buttons missing");
        for (auto *b : buttons) {
            const auto symbol = b->property("symbol").toString().at(0).toLatin1();
            window.restore(solved);
            click(b, Qt::LeftButton, Qt::ShiftModifier);
            const auto once = window.rawFacelets();
            std::string expected = format_facelets(solved_facelets());
            std::array<std::int8_t, 6> centers;
            centers.fill(-1);
            const std::array<Move, 1> move = {Move{symbol, 1}};
            editor::apply_moves_raw(expected, centers, move);
            check(once == expected, "Shift must not change turn-button power");
            click(b, Qt::RightButton);
            check(window.rawFacelets() == format_facelets(solved_facelets()),
                  "Right button must apply inverse");
        }
        check(window.findChildren<QPushButton *>("resetButton").size() == 9, "Nine reset buttons missing");
        window.resetEditor(editor::Reset::Empty, editor::Pieces::Corners);
        const auto emptyCorners = window.pattern();
        check(std::all_of(emptyCorners.cp.begin(), emptyCorners.cp.end(), [](int n) { return n < 0; }),
              "Corner empty reset failed");
        window.resetEditor(editor::Reset::Clean);
        window.setView(1);
        shot("-2d-day");
        window.setView(2);
        shot("-3d-day");
        window.setView(0);
        // Language toggle (Chinese <-> English)
        auto *langBtn = window.findChild<QToolButton *>("langToggle");
        check(langBtn != nullptr, "Language toggle button missing");
        langBtn->click();
        check(window.english() && window.findChild<QPushButton *>("solveCurrent")->text() == "Solve Cube",
              "English UI toggle did not update labels");
        check(!window.statusBar()->currentMessage().contains(QRegularExpression("[\\x{4e00}-\\x{9fff}]")),
              "Status bar stayed Chinese");
        shot("-initial-en-day");
        langBtn->click();
        check(!window.english() && window.findChild<QPushButton *>("solveCurrent")->text() == "求解当前情况",
              "Chinese UI toggle did not restore labels");
        // Formula input right-click context menu must be fully Chinese in Chinese mode
        {
            auto *input = window.findChild<QLineEdit *>("formulaInput");
            std::unique_ptr<QMenu> ctx(input->createStandardContextMenu());
            QStringList items;
            for (auto *a : ctx->actions())
                if (!a->isSeparator())
                    items << a->text();
            const auto joined = items.join("\n");
            check(joined.contains("撤销") && joined.contains("复制") && joined.contains("粘贴") &&
                      joined.contains("全选") && !joined.contains("Paste") && !joined.contains("Select All"),
                  "Formula input context menu was not fully localized to Chinese");
            input->setText("R U R' U'");
            settle();
            QToolButton *clear = nullptr;
            for (auto *button : input->findChildren<QToolButton *>())
                if (button->isVisible())
                    clear = button;
            check(clear != nullptr, "Formula input clear button missing");
            const int centerGap = std::abs(clear->geometry().center().y() - input->rect().center().y());
            shot("-formula-input", window.findChild<QGroupBox *>("formulaInputGroup"));
            // Optional palettes and color letters; the default palette is untouched.
            {
                auto *defaults = window.findChild<QAction *>("palettePreset0");
                auto *soft = window.findChild<QAction *>("palettePreset1");
                auto *contrast = window.findChild<QAction *>("palettePreset2");
                auto *letters = window.findChild<QAction *>("stickerLettersAction");
                check(defaults && soft && contrast && letters, "Palette / sticker letter actions missing");
                std::vector<CubeCanvas *> canvases;
                for (auto *widget : window.findChildren<QWidget *>())
                    if (auto *canvas = dynamic_cast<CubeCanvas *>(widget))
                        canvases.push_back(canvas);
                CubeCanvas *editorCanvas = nullptr;
                for (auto *canvas : canvases)
                    if (canvas->isVisible() && canvas->width() > 200)
                        editorCanvas = canvas;
                check(editorCanvas != nullptr, "Editor canvas missing");
                check(editorCanvas->colors()[1] == QColor(238, 0, 0) && defaults->isChecked(),
                      "Default palette must stay the program default");
                soft->trigger();
                check(editorCanvas->colors()[1] == QColor("#c41e3a") && editorCanvas->colors()[5] == QColor("#0051ba") &&
                          soft->isChecked() && !defaults->isChecked(),
                      "Soft palette not applied");
                letters->trigger();
                check(letters->isChecked() && editorCanvas->colorLetters(), "Sticker letters not enabled");
                shot("-letters-soft-day");
                contrast->trigger();
                check(editorCanvas->colors()[2] == QColor("#00b36b") && contrast->isChecked(), "High-contrast palette not applied");
                window.setDark(true);
                shot("-letters-contrast-night");
                window.setDark(false);
                letters->trigger();
                defaults->trigger();
                check(!editorCanvas->colorLetters() && editorCanvas->colors()[1] == QColor(238, 0, 0) && defaults->isChecked(),
                      "Restoring default palette / hiding letters failed");
                for (auto *canvas : canvases)
                    check(!canvas->colorLetters(), "Sticker letters still on after toggling off");
            }
            // Status hint follows the held modifier; the brush caption names its number key.
            check(window.idleStatusHint(Qt::NoModifier).contains("Shift / Ctrl") &&
                      window.idleStatusHint(Qt::ControlModifier).startsWith("Ctrl") &&
                      window.idleStatusHint(Qt::ShiftModifier).startsWith("Shift") &&
                      window.idleStatusHint(Qt::ShiftModifier | Qt::ControlModifier).startsWith("Shift"),
                  "Modifier-specific status hints wrong");
            {
                auto *caption = window.findChild<QLabel *>("brushCaption");
                check(caption && QRegularExpression("^画笔 · [1-6]$").match(caption->text()).hasMatch(),
                      "Brush caption must show the number key");
            }
            check(centerGap <= 1 && input->width() - clear->geometry().right() - 1 <= 10,
                  QString("Formula input clear button is not vertically centered at the right edge: input %1x%2, button %3,%4 %5x%6")
                      .arg(input->width()).arg(input->height()).arg(clear->x()).arg(clear->y())
                      .arg(clear->width()).arg(clear->height()).toStdString().c_str());
            input->clear();
        }
        // Inverse formula button check
        window.applyFormula("R U F'");
        window.applyInverseFormula("R U F'");
        check(window.rawFacelets() == format_facelets(solved_facelets()),
              "Inverse formula button did not invert applied moves");
        // ZBLS preset check: LL gray '?', 4 U-edges top-color Ctrl orientation markers, F2L solved
        auto *zblsBtn = window.findChild<QToolButton *>("presetZbls");
        check(zblsBtn != nullptr, "ZBLS preset chip missing");
        zblsBtn->click();
        const auto &zblsRaw = window.rawFacelets();
        check(zblsRaw[1] == '0' && zblsRaw[3] == '0' && zblsRaw[5] == '0' && zblsRaw[7] == '0' &&
                  zblsRaw[0] == '?' && zblsRaw[2] == '?' && zblsRaw[6] == '?' && zblsRaw[8] == '?' &&
                  zblsRaw[19] == '?' && zblsRaw[22] == 'F' && zblsRaw[25] == 'F' && zblsRaw[31] == 'D',
              "ZBLS preset stickers did not match specification");
        check(static_cast<bool>(validate_pattern(window.pattern())), "ZBLS preset must produce a valid pattern");
        if (auto *letters = window.findChild<QAction *>("stickerLettersAction")) {
            letters->trigger();
            shot("-letters-zbls-day");
            letters->trigger();
        }
        shot("-zbls-day");
        // OLLCP / COLL preset check: F2L + U corners solved, 4 U edges top-color orientation only
        auto *ollcpBtn = window.findChild<QToolButton *>("presetOllcp");
        check(ollcpBtn != nullptr, "OLLCP/COLL preset chip missing");
        ollcpBtn->click();
        const auto &ollcpRaw = window.rawFacelets();
        check(ollcpRaw[0] == 'U' && ollcpRaw[2] == 'U' && ollcpRaw[6] == 'U' && ollcpRaw[8] == 'U' &&
                  ollcpRaw[18] == 'F' && ollcpRaw[20] == 'F' &&
                  ollcpRaw[1] == '0' && ollcpRaw[3] == '0' && ollcpRaw[5] == '0' && ollcpRaw[7] == '0' &&
                  ollcpRaw[10] == '?' && ollcpRaw[19] == '?' && ollcpRaw[37] == '?' && ollcpRaw[46] == '?',
              "OLLCP/COLL preset stickers did not match specification");
        check(static_cast<bool>(validate_pattern(window.pattern())),
              "OLLCP/COLL preset must produce a valid pattern");
        shot("-ollcp-day");
        // Cross / XC / XXC / XXXC quick solver builder & dialog verification across bottom colors
        {
            const auto scr = cube::apply(CubeState{}, parse_moves("R U2 F' L D' B2"));
            const auto whiteXC = buildXCrossPattern(scr, 0, 1); // White bottom + FR slot
            check(whiteXC.rotationText == "x2" && static_cast<bool>(validate_pattern(whiteXC.pattern)),
                  "White-bottom XCross pattern invalid");
            const auto greenXXXC = buildXCrossPattern(scr, 2, 1 | 2 | 4); // Green bottom + 3 slots (XXXC)
            check(greenXXXC.rotationText == "x'" && static_cast<bool>(validate_pattern(greenXXXC.pattern)),
                  "Green-bottom XXXCross pattern invalid");
            XCrossDialog typedOnly(std::nullopt, window.canvas()->colors(), 1.0, &window);
            const auto sources = typedOnly.findChildren<QRadioButton *>();
            check(sources.size() == 2 && !sources[0]->isEnabled() && !sources[0]->isChecked() && sources[1]->isChecked(),
                  "An incomplete editor cube must not be offered to the Cross solver");
            XCrossDialog xcDialog(scr, window.canvas()->colors(), 1.0, &window);
            xcDialog.show();
            QCoreApplication::processEvents();
            check(xcDialog.hasSlotSwatchIcon(0) && xcDialog.hasSlotSwatchIcon(1) &&
                      xcDialog.hasSlotSwatchIcon(2) && xcDialog.hasSlotSwatchIcon(3),
                  "XCross dialog slots must display color swatch icons");
            check(xcDialog.preRotationMode() == PatternPreRotation::YOnly,
                  "XCross dialog pre-rotation should default to YOnly (finishes on D)");
            check(xcDialog.slotButtonText(0) == "白-蓝红 Pair" &&
                      xcDialog.slotButtonText(1) == "白-蓝橙 Pair" &&
                      xcDialog.slotButtonText(2) == "白-绿红 Pair" &&
                      xcDialog.slotButtonText(3) == "白-绿橙 Pair",
                  "Default White-bottom XCross slot color labels mismatch");
            xcDialog.selectBottomFace(3); // Switch to Yellow bottom
            QCoreApplication::processEvents();
            check(xcDialog.slotButtonText(0) == "黄-绿红 Pair" &&
                      xcDialog.slotButtonText(1) == "黄-绿橙 Pair" &&
                      xcDialog.slotButtonText(2) == "黄-蓝红 Pair" &&
                      xcDialog.slotButtonText(3) == "黄-蓝橙 Pair",
                  "Yellow-bottom XCross slot color labels mismatch");
            xcDialog.selectBottomFace(0); // Back to White bottom
            xcDialog.toggleSlot(2);       // Select White-Green-Red
            QCoreApplication::processEvents();
            check(formatDisplayMoves(parse_moves("y' R' U' R"), true) == "[y'] R' U' R" &&
                      formatDisplayMoves(parse_moves("x' y U R U' R'"), true) == "[x' y] [U] R U' R'" &&
                      formatDisplayMoves(parse_moves("U R U' R'"), true) == "[U] R U' R'",
                  "Pre-rotation and pre-AUF bracket display formatting mismatch");
            shot("-xcross-dialog", &xcDialog);
            xcDialog.close();
        }
        window.resetEditor(editor::Reset::Clean);
        const auto path = QString::fromUtf8(CUBE_PROJECT_ROOT) + "/temp/ui-v2-roundtrip.cex";
        window.restore(pattern_from_cube(CubeState{}, true));
        window.editSticker(0, Qt::RightButton, Qt::NoModifier);
        const auto editor = window.rawFacelets();
        window.savePath(path);
        window.restore(solved);
        window.loadPath(path);
        check(window.rawFacelets() == editor, "Workspace discarded incomplete editor state");
        check(std::all_of(window.centerOrientations().begin(), window.centerOrientations().end(),
                          [](int x) { return x == 0; }),
              "Workspace discarded center constraints");
        {
            QFile file(path);
            check(file.open(QIODevice::ReadOnly), "Test fixture open failed");
            auto object = QJsonDocument::fromJson(file.readAll()).object();
            auto text = object["editor"].toString();
            text[4] = '?';
            object["editor"] = text;
            file.close();
            check(file.open(QIODevice::WriteOnly), "Test fixture open failed");
            file.write(QJsonDocument(object).toJson());
            file.close();
            bool rejected = false;
            try {
                window.loadPath(path);
            } catch (const std::exception &) {
                rejected = true;
            }
            check(rejected, "Invalid center color must not reach painting");
        }
        window.restore(solved);
        window.applyFormula("Rs R-1 L");
        check(window.pattern() == solved, "Legacy Rs / -1 input was not applied");
        const auto emptyWorkspace = QString::fromUtf8(CUBE_PROJECT_ROOT) + "/temp/ui-v3-empty.cex";
        window.savePath(emptyWorkspace);
        {
            const auto testPath = QString::fromUtf8(CUBE_PROJECT_ROOT) + "/temp/ui-v4-policy.cex";
            const auto ur = pattern_from_cube(cube::apply(CubeState{}, parse_moves("U R")));
            for (bool generate : {false, true}) {
                FormulaWindow search(ur, generate, [&](ResultData data) { window.addFormula(std::move(data)); });
                search.smokeConfigure(ur, 2);
                search.setModuloU(false);
                search.startSearch();
                QElapsedTimer timer;
                timer.start();
                while (search.busy() && timer.elapsed() < 5000) QApplication::processEvents();
                check(!search.busy() && search.resultCount() == 1, "Expected exact UR search");
                search.addResults();
                window.savePath(testPath);
                window.loadPath(testPath);
                const auto d = window.rows().front()->result().value();
                check(d.generate == generate && d.search["modulo_u"] == false &&
                          apply_pattern(d.start, d.moves) == d.terminal, "Workspace search semantics lost");
                QFile file(testPath);
                check(file.open(QIODevice::ReadOnly), "Cannot read workspace");
                auto obj = QJsonDocument::fromJson(file.readAll()).object();
                file.close();
                auto records = obj["records"].toArray();
                auto record = records[0].toObject();
                record.remove("search");
                record.remove("residual_u");
                if (generate) {
                    auto start = record["start"].toObject();
                    start["center_ori"] = QJsonArray{-1, -1, -1, -1, -1, -1};
                    record["start"] = start;
                }
                records[0] = record;
                obj["version"] = 3;
                obj["records"] = records;
                check(file.open(QIODevice::WriteOnly), "Cannot write v3 fixture");
                file.write(QJsonDocument(obj).toJson());
                file.close();
                window.loadPath(testPath);
                check(!window.rows().front()->result()->optimalityProven, "Modified file restored proof flag");
                window.savePath(testPath);
                window.loadPath(testPath);
                check(window.rows().front()->result()->moves == d.moves, "Legacy migration lost formula");
                window.startReplay(d);
                window.loadPath(emptyWorkspace);
                window.replayStep();
                check(window.pattern() == solved, "Replay crossed workspace boundary");
            }
            window.applyFormula("R");
            bool prompted = false;
            QTimer::singleShot(0, &window, [&] {
                if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                    prompted = true;
                    box->reject();
                }
            });
            check(!window.close() && prompted, "Closing an edited cube without results needs a save prompt");
            window.loadPath(emptyWorkspace);
        }
        window.collapseResults();
        check(window.rows().empty(), "Formula workflow fixture must have no main-window results");
        auto *panel = window.openFormula(solved, false);
        check(!window.leftVisible(), "Opening formula window must leave main results collapsed");
        check(panel->isWindow() && panel->isVisible(), "Formula search must open a separate visible window");
        check(!panel->busy() && panel->startText() == "开始搜索", "Opening formula mode started search");
        check(panel->resultCount() == 0, "New formula window must start with an empty buffer");
        auto *preRotCombo = panel->findChild<QComboBox *>("formulaPreRotation");
        check(preRotCombo != nullptr && preRotCombo->currentIndex() == 0,
              "Formula pre-rotation combo missing or not defaulting to None");
        panel->setPreRotationMode(PatternPreRotation::YOnly);
        check(preRotCombo->currentIndex() == 1 && panel->request().pre_rotation == PatternPreRotation::YOnly &&
                  panel->request().require_d_on_d,
              "Formula pre-rotation YOnly mode did not wire to request");
        panel->setPreRotationMode(PatternPreRotation::All24);
        check(preRotCombo->currentIndex() == 2 && panel->request().pre_rotation == PatternPreRotation::All24 &&
                  panel->request().require_d_on_d,
              "Formula pre-rotation All24 mode did not wire to request");
        panel->setPreRotationMode(PatternPreRotation::None);
        check(!panel->request().require_d_on_d, "Formula pre-rotation None should not force require_d_on_d");
        shot("-formula-day", panel);
        window.setDark(true);
        shot("-formula-night", panel);
        window.setDark(false);
        panel->smokeConfigure(solved, 0);
        panel->startSearch();
        check(panel->busy() && panel->startText() == "停止搜索",
              "Starting formula search did not change real worker state");
        check(!window.leftVisible() && window.rows().empty(),
              "Starting formula search must not change main results");
        auto *timer = new QTimer(&window);
        timer->setInterval(25);
        QObject::connect(
            timer, &QTimer::timeout, &window,
            [&window, &app, log, check, fail, shot, timer, stage, attempts, checks, panel, emptyWorkspace] {
                try {
                    if (++*attempts > 2200)
                        throw std::runtime_error("UI smoke timeout");
                    if (*stage == 0 && !panel->busy()) {
                        check(panel->resultCount() == 1, "Formula zero-goal result missing");
                        check(
                            !window.leftVisible() && window.rows().empty(),
                            "Actual formula results must stay in popup without expanding or adding to main");
                        auto *add = panel->findChild<QPushButton *>("formulaAdd");
                        auto *clear = panel->findChild<QPushButton *>("formulaClear");
                        auto *start = panel->findChild<QPushButton *>("formulaStart");
                        check(add && clear && start, "Original formula action buttons missing");
                        for (auto *button : {start, clear, add}) {
                            const QRect area(button->mapTo(panel, QPoint(0, 0)), button->size());
                            check(panel->rect().contains(area),
                                  "Formula action button clipped outside popup");
                        }
                        add->click();
                        QCoreApplication::processEvents();
                        if (window.screen()->availableGeometry().contains(window.frameGeometry()))
                            check(
                                (window.frameGeometry().center() -
                                 window.screen()->availableGeometry().center())
                                        .manhattanLength() < 5,
                                "Expanding the main results should center the complete window on its screen");
                        check(window.leftVisible() && window.rows().size() == 1,
                              "First Add must expand main results and copy buffered formula");
                        auto *toggleMain = window.findChild<QAction *>("toggleMainWindowAction");
                        check(toggleMain && toggleMain->text() == "收起主窗口",
                              "Expanded main window must display '收起主窗口' in Options menu");
                        auto first = window.rows().front()->result();
                        check(first && first->formula && first->moves.empty() && first->turns == 0,
                              "Add changed verified zero-step formula content or count");
                        check(panel->resultCount() == 1, "Add must retain original text and result buffer");
                        add->click();
                        check(window.rows().size() == 2, "Repeated Add must copy all formulas again");
                        clear->click();
                        check(panel->resultCount() == 0 && window.rows().size() == 2,
                              "Clear must clear only popup buffer, preserving added main rows");
                        window.collapseResults();
                        panel->smokeConfigure(
                            pattern_from_cube(cube::apply(CubeState{}, parse_moves("R U F L B"))), 20);
                        panel->startSearch();
                        check(!clear->isEnabled() && add->isEnabled(),
                              "During search original Clear must be disabled and Add remain available");
                        panel->stopSearch();
                        check(panel->startText() == "停止中…",
                              "Stop request must reflect pending cancellation");
                        ++*stage;
                    } else if (*stage == 1 && !panel->busy()) {
                        check(panel->startText() == "开始搜索", "Stop did not restore button");
                        check(!window.leftVisible() && window.rows().size() == 2,
                              "Cancellation must not expand or alter main results");
                        panel->clearResults();
                        panel->smokeConfigure(pattern_from_cube(CubeState{}), 0);
                        panel->startSearch();
                        ++*stage;
                    } else if (*stage == 2 && !panel->busy()) {
                        check(panel->resultCount() == 1, "Formula restart failed");
                        check(!window.leftVisible() && window.rows().size() == 2,
                              "Restarted search must retain results exclusively in popup");
                        shot("-formula-results-day", panel);
                        // Compact status line; the full text stays in its tooltip.
                        check(panel->statusLineText().contains("1 条") && !panel->statusLineText().contains("节点") &&
                                  panel->statusLineFullText().contains("节点"),
                              "Formula status line must be compact with full tooltip");
                        {
                            auto *output = panel->findChild<QPlainTextEdit *>("formulaOutput");
                            check(output != nullptr, "Formula output missing");
                            QPoint linePos(-1, -1);
                            for (auto block = output->document()->begin(); block.isValid(); block = block.next())
                                if (block.text().contains("(0f")) {
                                    linePos = output->cursorRect(QTextCursor(block)).center() + QPoint(4, 0);
                                    break;
                                }
                            check(linePos.y() >= 0 && panel->resultIndexAt(linePos) == 0,
                                  "Result line under the cursor not resolved");
                            check(panel->resultIndexAt(QPoint(4, output->viewport()->height() - 3)) == -1,
                                  "Empty area must not resolve to a result");
                            QMouseEvent move(QEvent::MouseMove, QPointF(linePos), QPointF(output->viewport()->mapToGlobal(linePos)),
                                             Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                            QApplication::sendEvent(output->viewport(), &move);
                            check(output->extraSelections().size() == 1, "Hovered result line must be highlighted");
                            QEvent leave(QEvent::Leave);
                            QApplication::sendEvent(output->viewport(), &leave);
                            check(output->extraSelections().isEmpty(), "Hover highlight must clear on leave");
                            const auto rowsBefore = window.rows().size();
                            panel->addSingleResult(0);
                            check(window.rows().size() == rowsBefore + 1, "Add-only-this must add exactly one row");
                        }
                        panel->hide();
                        window.loadPath(emptyWorkspace);
                        window.collapseResults();
                        check(window.rows().empty(),
                              "Empty workspace did not reset result screenshot fixture");
                        auto *row = window.addOrdinary(
                            pattern_from_cube(cube::apply(CubeState{}, parse_moves("R U F'"))), false);
                        row->setPatternName("普通求解");
                        TwoPhaseOptions options;
                        row->start(options, {});
                        ++*stage;
                    } else if (*stage == 3 && !window.rows().back()->busy()) {
                        auto *row = window.rows().back();
                        auto data = row->result();
                        check(data.has_value(), "Ordinary solve missing");
                        check(is_solved(completeCube(data->terminal)), "Ordinary solve not exact");
                        check(!data->optimalityProven, "Two-phase result must not claim global optimality");
                        row->setOptimal(true);
                        OptimalOptions options;
                        options.time_limit = std::chrono::seconds(5);
                        row->start({}, options);
                        ++*stage;
                    } else if (*stage == 4 && !window.rows().back()->busy()) {
                        auto data = window.rows().back()->result();
                        check(data && data->optimalityProven && data->turns == 3,
                              "Real optimal checkbox not wired");
                        check(window.rows().size() == 1,
                              "Ordinary screenshot must show one compact original row");
                        check(window.rows().back()->height() < 220, "Original result row must be compact");
                        QAction *statistics = nullptr;
                        for (auto *action : window.findChildren<QAction *>())
                            if (action->text() == "搜索统计")
                                statistics = action;
                        check(statistics != nullptr, "Statistics menu missing");
                        bool histogram = false;
                        QTimer::singleShot(0, &window, [&] {
                            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                            if (!dialog)
                                return;
                            auto *text = dialog->findChild<QPlainTextEdit *>("searchStatistics");
                            histogram = text && text->toPlainText().contains("已最优求解的魔方：1") &&
                                        text->toPlainText().contains("3f*：1");
                            shot("-statistics", dialog);
                            dialog->reject();
                        });
                        statistics->trigger();
                        check(histogram, "Statistics must group actual algorithm results by step count and "
                                         "proven optimum");
                        window.restore(window.rows().back()->input());
                        window.resize(1280, 840);
                        shot("-ordinary-day");
                        window.setDark(true);
                        shot("-ordinary-night");
                        window.setDark(false);
                        const auto path = QString::fromUtf8(CUBE_PROJECT_ROOT) + "/temp/ui-v3-results.cex";
                        window.savePath(path);
                        window.loadPath(path);
                        check(window.rows().size() == 1 && window.rows().front()->result().has_value(),
                              "Ordinary workspace roundtrip failed");
                        check(window.rows().front()->result()->optimalityProven,
                              "Workspace roundtrip must preserve verified optimality flag");
                        const auto ordinaryText =
                            QString::fromUtf8(CUBE_PROJECT_ROOT) + "/temp/ui-v3-ordinary.txt";
                        window.savePath(ordinaryText, true);
                        window.loadPath(ordinaryText);
                        check(window.rows().size() == 1 && window.rows().front()->generated(),
                              "Legacy text must load in original Generator direction");
                        auto generated = window.rows().front()->result();
                        check(generated &&
                                  apply_pattern(generated->start, generated->moves) == generated->terminal,
                              "Legacy generator formula failed real replay");
                        panel->findChild<QPushButton *>("formulaAdd")->click();
                        check(window.rows().size() == 2 && window.rows().back()->isFormula(),
                              "Formula Add must share the ordinary main results list");
                        const auto count = window.rows().size();
                        window.savePath(path);
                        window.loadPath(path);
                        check(window.rows().size() == count && window.rows().back()->isFormula(),
                              "Mixed workspace roundtrip failed");
                        for (const auto *row : window.rows()) {
                            const auto value = row->result();
                            check(value && turn_count(value->moves) == value->turns &&
                                      rotation_count(value->moves) == value->rotations &&
                                      apply_pattern(value->start, value->moves) == value->terminal,
                                  "Workspace changed raw actions, counters or terminal state");
                        }
                        {
                            QFile file(path);
                            check(file.open(QIODevice::ReadOnly), "Result fixture open failed");
                            auto object = QJsonDocument::fromJson(file.readAll()).object();
                            auto records = object["records"].toArray();
                            auto record = records[0].toObject();
                            // Keep a physically self-consistent action/terminal pair, but lie about its
                            // target.
                            record["pattern"] = records[1].toObject()["pattern"];
                            records[0] = record;
                            object["records"] = records;
                            file.close();
                            check(file.open(QIODevice::WriteOnly), "Forged result fixture open failed");
                            file.write(QJsonDocument(object).toJson());
                            file.close();
                            bool invalidTargetRejected = false;
                            try {
                                window.loadPath(path);
                            } catch (const std::exception &) {
                                invalidTargetRejected = true;
                            }
                            check(invalidTargetRejected && window.rows().size() == count,
                                  "Invalid formula goal must be rejected before replacing existing results");
                        }
                        const auto legacy = QString::fromUtf8(CUBE_PROJECT_ROOT) + "/temp/ui-v2-preserve.txt";
                        {
                            QFile file(legacy);
                            check(file.open(QIODevice::WriteOnly), "Test fixture open failed");
                            file.write("preserve-original");
                        }
                        panel->show();
                        panel->close();
                        check(!panel->isVisible() && panel->resultCount() == 0 &&
                                  window.rows().size() == count,
                              "Closing idle popup must clear its buffer without deleting transferred main "
                              "results");
                        bool rejected = false;
                        try {
                            window.savePath(legacy, true);
                        } catch (const std::exception &) {
                            rejected = true;
                        }
                        check(rejected, "Mixed formulas must not be flattened into legacy TXT");
                        {
                            QFile file(legacy);
                            check(file.open(QIODevice::ReadOnly), "Test fixture open failed");
                            check(file.readAll() == "preserve-original",
                                  "Rejected export truncated original file");
                        }
                        // Retain a real result while checking original Escape load cancellation.
                        window.loadPath(emptyWorkspace);
                        auto *row = window.addOrdinary(pattern_from_cube(CubeState{}), false);
                        row->start({}, {});
                        ++*stage;
                    } else if (*stage == 5 && !window.rows().empty() && !window.rows().back()->busy()) {
                        // Original Escape cancels loading without terminating unrelated searches.
                        const auto cancelPath =
                            QString::fromUtf8(CUBE_PROJECT_ROOT) + "/temp/ui-v3-load-cancel.txt";
                        {
                            QFile file(cancelPath);
                            check(file.open(QIODevice::WriteOnly), "Load cancellation fixture open failed");
                            for (int i = 0; i < 130; ++i)
                                file.write("R //cancel-test\n");
                        }
                        QTimer::singleShot(0, &window, [&window] {
                            QKeyEvent key(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                            QApplication::sendEvent(&window, &key);
                        });
                        bool cancelled = false;
                        try {
                            window.loadPath(cancelPath);
                        } catch (const std::exception &e) {
                            cancelled = QString::fromUtf8(e.what()).contains("取消");
                        }
                        check(cancelled && window.rows().size() == 1,
                              "Escape load cancellation must retain existing main rows");
                        QAction *scramble = nullptr;
                        for (auto *action : window.findChildren<QAction *>())
                            if (action->text() == "生成 WCA 打乱（原版）")
                                scramble = action;
                        check(scramble != nullptr, "Original five-scramble menu action missing");
                        scramble->trigger();
                        ++*stage;
                    } else if (*stage == 6 && window.rows().size() == 5 &&
                               std::all_of(window.rows().begin(), window.rows().end(),
                                           [](auto *r) { return !r->busy() && r->result().has_value(); })) {
                        for (auto *row : window.rows()) {
                            const auto data = row->result();
                            check(data->generate && !data->formula && data->turns <= 21 &&
                                      apply_pattern(data->start, data->moves) == data->terminal,
                                  "Original five-scramble action must contain actual verified generators");
                        }
                        {
                            const std::array<QColor, 7> defaults = {
                                QColor(255, 255, 255), QColor(238, 0, 0),   QColor(0, 216, 0),
                                QColor(254, 254, 0),   QColor(255, 161, 0), QColor(0, 0, 242),
                                QColor(128, 128, 128)};
                            check(window.canvas()->colors() == defaults,
                                  "Legacy WCA scrambles must preserve user palette");
                        }
                        // Delete key inside formulaInput must NOT delete a selected ResultRow.
                        {
                            const auto beforeCount = window.rows().size();
                            window.rows().front()->setSelected(true);
                            auto *input = window.findChild<QLineEdit *>("formulaInput");
                            input->setText("R U");
                            input->setFocus(Qt::MouseFocusReason);
                            input->setCursorPosition(0);
                            QCoreApplication::processEvents();
                            QKeyEvent delKey(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
                            QApplication::sendEvent(input, &delKey);
                            check(window.rows().size() == beforeCount,
                                  "Delete key inside formulaInput must not delete selected result rows");
                            input->clear();
                            window.setFocus();
                        }
                        // Editor Undo / Redo buttons.
                        {
                            window.restore(pattern_from_cube(CubeState{}));
                            auto *undoBtn = window.findChild<QToolButton *>("undoButton");
                            auto *redoBtn = window.findChild<QToolButton *>("redoButton");
                            check(undoBtn && redoBtn, "Undo/Redo buttons missing");
                            window.applyFormula("R U");
                            const auto afterMoves = window.rawFacelets();
                            check(undoBtn->isEnabled(), "Undo button must enable after applyFormula");
                            undoBtn->click();
                            check(window.rawFacelets() == format_facelets(solved_facelets()),
                                  "Undo button did not restore previous editor state");
                            check(redoBtn->isEnabled(), "Redo button must enable after Undo");
                            redoBtn->click();
                            check(window.rawFacelets() == afterMoves,
                                  "Redo button did not reapply undone editor state");
                        }
                        // Batch symmetry tools: expandFirstCube & addAllNonisomorphicInverses & symmetry info.
                        {
                            window.loadPath(emptyWorkspace);
                            window.collapseResults();
                            const auto asym = pattern_from_cube(
                                cube::apply(CubeState{}, parse_moves("R U F' L2 D")));
                            auto *asymRow = window.addOrdinary(asym, false);
                            asymRow->setSelected(true);
                            auto *symInfoAction = [&]() -> QAction * {
                                for (auto *a : window.findChildren<QAction *>())
                                    if (a->text() == "标注选中魔方对称信息")
                                        return a;
                                return nullptr;
                            }();
                            check(symInfoAction != nullptr, "Add Symmetry Info action missing");
                            symInfoAction->trigger();
                            check(asymRow->patternName().contains("C1"),
                                  "Add Symmetry Info did not annotate pattern name");
                            auto *invAction = window.findChild<QAction *>("addAllInversesAction");
                            check(invAction != nullptr, "Add All Nonisomorphic Inverses action missing");
                            const auto preInvCount = window.rows().size();
                            invAction->trigger();
                            if (!is_isomorphic(completeCube(asym).cubies,
                                               cube::inverse(completeCube(asym).cubies), false)) {
                                check(window.rows().size() == preInvCount + 1,
                                      "Add All Nonisomorphic Inverses must add non-self-isomorphic inverse");
                            }
                            auto *expandAction = window.findChild<QAction *>("expandFirstAction");
                            check(expandAction != nullptr, "Expand First Cube action missing");
                            expandAction->trigger();
                            check(window.rows().size() > preInvCount + 1,
                                  "Expand First Cube did not add symmetric conjugates");
                        }
                        checkOriginalFeatures(window, check, shot);
                        // Open Pattern Editor dialog and close cleanly.
                        {
                            auto *patAction = window.findChild<QAction *>("patternEditorMenuAction");
                            patAction->trigger();
                            QCoreApplication::processEvents();
                            auto *patDlg = window.findChild<QDialog *>("patternEditorDialog");
                            check(patDlg && patDlg->isVisible(), "PatternEditorDialog did not open");
                            patDlg->close();
                            QCoreApplication::processEvents();
                        }
                        // Verify 4 new UX upgrades: synced help language, synced result-row views,
                        // spaceless/R'2 formula parsing, and customizable shortcuts.
                        check(window.helpFilePath().endsWith("/help/index.html"),
                              "Chinese UI must resolve help/index.html");
                        window.setEnglish(true);
                        check(window.helpFilePath().endsWith("/help/index.en.html"),
                              "English UI must resolve help/index.en.html");
                        window.setEnglish(false);
                        window.setView(1);
                        check(!window.rows().empty() &&
                                  window.rows().front()->thumbnail()->view() == CubeCanvas::View::Net2D,
                              "Left result rows must follow 2D Net main view");
                        window.setView(2);
                        check(window.rows().front()->thumbnail()->view() == CubeCanvas::View::Cube3D,
                              "Left result rows must follow 3D Cube main view");
                        auto *addedIn3d = window.addOrdinary(pattern_from_cube(CubeState{}), false);
                        check(addedIn3d->thumbnail()->view() == CubeCanvas::View::Cube3D,
                              "Newly added result rows must inherit active view mode");
                        {
                            // Dragging the main 3D cube must rotate left-pane thumbnails in sync.
                            auto *mainCanvas = window.canvas();
                            const QPointF start = mainCanvas->rect().center();
                            const QPointF end = start + QPointF(60, -24);
                            QMouseEvent down(QEvent::MouseButtonPress, start, mainCanvas->mapToGlobal(start),
                                             Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                            QApplication::sendEvent(mainCanvas, &down);
                            QMouseEvent move(QEvent::MouseMove, end, mainCanvas->mapToGlobal(end),
                                             Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                            QApplication::sendEvent(mainCanvas, &move);
                            QMouseEvent up(QEvent::MouseButtonRelease, end, mainCanvas->mapToGlobal(end),
                                           Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                            QApplication::sendEvent(mainCanvas, &up);
                            check(std::abs(addedIn3d->thumbnail()->yaw() - mainCanvas->yaw()) < 1e-6 &&
                                      std::abs(addedIn3d->thumbnail()->pitch() - mainCanvas->pitch()) < 1e-6 &&
                                      std::abs(mainCanvas->yaw() - 30.0) > 1.0,
                                  "Left-pane 3D thumbnails must follow main 3D drag camera");
                            mainCanvas->resetCamera();
                            check(std::abs(addedIn3d->thumbnail()->yaw() - 30.0) < 1e-6 &&
                                      std::abs(addedIn3d->thumbnail()->pitch() - 35.0) < 1e-6,
                                  "Resetting main 3D camera must reset left-pane thumbnails too");
                        }
                        window.setView(0);
                        window.restore(pattern_from_cube(CubeState{}));
                        window.applyFormula("RUR'U'R'2");
                        check(window.rawFacelets() ==
                                  format_facelets(to_facelets(cube::apply(CubeState{}, parse_moves("R U R' U' R2")))),
                              "Main window formula input must parse spaceless and R'2 notation");
                        check(window.findChild<QAction *>("shortcutsMenuAction") != nullptr,
                              "Keyboard shortcuts menu action missing");
                        check(window.shortcutFor("apply_formula") == QKeySequence(Qt::CTRL | Qt::Key_Return),
                              "Default Ctrl+Enter shortcut for apply_formula missing");
                        window.setShortcutFor("apply_formula", QKeySequence(Qt::CTRL | Qt::Key_E));
                        check(window.shortcutFor("apply_formula") == QKeySequence(Qt::CTRL | Qt::Key_E),
                              "Custom shortcut update failed");
                        window.setShortcutFor("apply_formula", QKeySequence(Qt::CTRL | Qt::Key_Return));
                        timer->stop();
                        if (!log.isEmpty()) {
                            QFile file(log);
                            if (file.open(QIODevice::WriteOnly))
                                file.write(
                                    QString(
                                        "PASS: %1 UI checks; original mouse/modifier/reset behavior, "
                                        "independent formula popup and buffered explicit/repeated Add, "
                                        "idle/start/stop/restart/Clear, actual two-phase and proven optimal "
                                        "search, day/night/2D/3D screenshots, workspace and legacy "
                                        "roundtrip, "
                                        "invalid-goal rejection and atomic rejected export, Chinese color "
                                        "picker, "
                                        "theme shortcut, proportional resizing, Escape load cancellation and "
                                        "original five-scramble action.\n")
                                        .arg(*checks)
                                        .toUtf8());
                        }
                        app.exit(0);
                    }
                } catch (const std::exception &e) {
                    timer->stop();
                    fail(QString::fromUtf8(e.what()));
                }
            });
        timer->start();
    } catch (const std::exception &e) {
        fail(QString::fromUtf8(e.what()));
    }
}
