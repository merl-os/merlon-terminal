#include "window.h"
#include "page.h"
#include "pane.h"
#include "titlebar.h"

#include <QAction>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

/** The window with real shells, in the offscreen platform. */
class WindowTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(m_folder.isValid());
    }

    void program_data()
    {
        QTest::addColumn<QStringList>("arguments");
        QTest::addColumn<QStringList>("program");
        QTest::addColumn<QStringList>("rest");
        QTest::newRow("none") << QStringList{u"t"_s, u"--workdir"_s, u"/"_s} << QStringList{} << QStringList{u"t"_s, u"--workdir"_s, u"/"_s};
        QTest::newRow("apart") << QStringList{u"t"_s, u"-e"_s, u"ls"_s, u"-e"_s, u"a b"_s} << QStringList{u"ls"_s, u"-e"_s, u"a b"_s} << QStringList{u"t"_s};
        QTest::newRow("a single line") << QStringList{u"t"_s, u"-e"_s, u"ls -l 'a b'"_s} << QStringList{u"ls"_s, u"-l"_s, u"a b"_s} << QStringList{u"t"_s};
        QTest::newRow("for the shell") << QStringList{u"t"_s, u"-e"_s, u"ls | wc"_s} << QStringList{u"/bin/sh"_s, u"-c"_s, u"ls | wc"_s} << QStringList{u"t"_s};
        QTest::newRow("nothing after it") << QStringList{u"t"_s, u"-e"_s} << QStringList{} << QStringList{u"t"_s};
    }
    void program()
    {
        QFETCH(QStringList, arguments);
        QTEST(Command::takeProgram(arguments), "program");
        QTEST(arguments, "rest");
    }

    void programInItsFolder()
    {
        Window window({.folder = m_folder.path(), .program = {u"/bin/sh"_s, u"-c"_s, u"pwd >here"_s}, .profile = {}, .colorScheme = {}});
        QFile written(m_folder.filePath(u"here"_s));
        QTRY_VERIFY(written.size() > 0);
        QVERIFY(written.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromLocal8Bit(written.readAll()).trimmed(), QDir(m_folder.path()).canonicalPath());
        // It closes when the program ends.
        QTRY_COMPARE(window.count(), 0);
    }

    void tabs()
    {
        Window window({.folder = m_folder.path(), .program = {}, .profile = {}, .colorScheme = {}});
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QCOMPARE(window.count(), 1);
        QVERIFY(window.current()->current()->isValid());
        QTRY_COMPARE(QDir(window.current()->current()->folder()).canonicalPath(), QDir(m_folder.path()).canonicalPath());

        // A new one opens in the same folder, and is the one that is seen.
        window.action(u"new-tab"_s)->trigger();
        QCOMPARE(window.count(), 2);
        Page *second = window.page(1);
        QCOMPARE(window.current(), second);
        QTRY_COMPARE(QDir(second->current()->folder()).canonicalPath(), QDir(m_folder.path()).canonicalPath());

        // They go round.
        window.action(u"next-tab"_s)->trigger();
        QCOMPARE(window.current(), window.page(0));
        window.action(u"previous-tab"_s)->trigger();
        QCOMPARE(window.current(), second);

        // When moving them, each one keeps its terminal.
        window.findChild<Tabs *>()->moveTab(1, 0);
        QCOMPARE(window.page(0), second);
        QCOMPARE(window.current(), second);

        // “exit” closes its tab, and the last one, the window.
        QTRY_VERIFY(second->current()->runningProgram().isEmpty());
        second->current()->sendText(u"exit\n"_s);
        QTRY_COMPARE(window.count(), 1);
        QVERIFY(window.current() && window.current() != second);
        QVERIFY(window.closeTab(0));
        QTRY_VERIFY(!window.isVisible());
    }

    void panes()
    {
        Window window({.folder = m_folder.path(), .program = {}, .profile = {}, .colorScheme = {}});
        window.show();
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        Page *page = window.current();
        Pane *left = page->current();
        QVERIFY(!left->headerVisible());

        page->split(Qt::Horizontal);
        QCOMPARE(page->panes().size(), 2);
        Pane *right = page->current();
        QVERIFY(right != left);
        QVERIFY(left->headerVisible() && right->headerVisible());

        page->split(Qt::Vertical);
        Pane *below = page->current();
        QCOMPARE(page->panes().size(), 3);
        QCoreApplication::processEvents();
        QVERIFY(left->width() > 100 && right->width() > 100 && below->height() > 100);
        QVERIFY(left->height() > right->height());

        page->moveFocus(Qt::UpArrow);
        QCOMPARE(page->current(), right);
        page->moveFocus(Qt::LeftArrow);
        QCOMPARE(page->current(), left);
        page->moveFocus(Qt::LeftArrow);
        QCOMPARE(page->current(), left);

        page->closeCurrent();
        QCOMPARE(page->panes().size(), 2);
        QTRY_VERIFY(right->isVisible() && below->isVisible());
        page->closeCurrent();
        QCOMPARE(page->panes().size(), 1);
        QVERIFY(!page->current()->headerVisible());
        page->closeCurrent();
        QTRY_COMPARE(window.count(), 0);
    }

    void renameTab()
    {
        Window window({.folder = m_folder.path(), .program = {}, .profile = {}, .colorScheme = {}});
        window.show();
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        Page *page = window.current();
        auto *tabs = window.findChild<Tabs *>();
        const QString automatic = page->autoTitle();

        // Inline editor commits on Return and escapes '&' in the tab bar.
        window.beginRenameTab(0);
        auto *edit = window.findChild<QLineEdit *>();
        QVERIFY(edit && edit->isVisible());
        edit->setText(u"Build & Logs"_s);
        QTest::keyClick(edit, Qt::Key_Return);
        QVERIFY(!edit->isVisible());
        QCOMPARE(page->customTitle(), u"Build & Logs"_s);
        QCOMPARE(page->title(), u"Build & Logs"_s);
        QCOMPARE(tabs->tabText(0), u"Build && Logs"_s);
        QCOMPARE(window.windowTitle(), u"Build & Logs"_s);

        // Escape cancels without changing the custom name.
        window.beginRenameTab(0);
        QVERIFY(edit->isVisible());
        edit->setText(u"Discarded"_s);
        QTest::keyClick(edit, Qt::Key_Escape);
        QVERIFY(!edit->isVisible());
        QCOMPARE(page->customTitle(), u"Build & Logs"_s);

        // Clearing restores the automatic shell title.
        window.beginRenameTab(0);
        edit->setText(u"   "_s);
        QTest::keyClick(edit, Qt::Key_Return);
        QVERIFY(page->customTitle().isEmpty());
        QCOMPARE(page->title(), automatic);
    }

    void tabColor()
    {
        Window window({.folder = m_folder.path(), .program = {}, .profile = {}, .colorScheme = {}});
        window.addTab({.folder = m_folder.path(), .program = {}, .profile = {}, .colorScheme = {}});
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        auto *tabs = window.findChild<Tabs *>();
        Page *first = window.page(0);
        Page *second = window.page(1);

        const QColor red(0xC4, 0x2B, 0x1C);
        const QColor blue(0x00, 0x5F, 0xB8);
        first->setTabColor(red);
        second->setTabColor(blue);
        QCOMPARE(tabs->tabColor(0), red);
        QCOMPARE(tabs->tabColor(1), blue);

        // Moving tabs keeps each tab's colour attached to it.
        tabs->moveTab(1, 0);
        QCOMPARE(window.page(0), second);
        QCOMPARE(tabs->tabColor(0), blue);
        QCOMPARE(tabs->tabColor(1), red);

        // Detaching a coloured tab to a new window preserves its colour.
        QPointer<Window> detached = window.movePageToNewWindow(second);
        QVERIFY(detached);
        QCOMPARE(detached->count(), 1);
        QCOMPARE(detached->page(0)->tabColor(), blue);
        QCOMPARE(detached->findChild<Tabs *>()->tabColor(0), blue);

        // Clearing resets it to invalid.
        first->setTabColor({});
        QVERIFY(!tabs->tabColor(0).isValid());

        detached->close();
        QCoreApplication::processEvents();
    }

    void themes()
    {
        Window window({.folder = m_folder.path(), .program = {}, .profile = {}, .colorScheme = {}});
        window.resize(600, 400);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        const QList<ColorScheme> schemes = Pane::colorSchemes();
        QVERIFY(!schemes.isEmpty());
        QVERIFY(Pane::findColorScheme(u"Solarized"_s).background.isValid());
        QVERIFY(Pane::findColorScheme(u"BlackOnWhite"_s).background.isValid());

        Page *page = window.current();
        Pane *pane = page->current();
        auto *tabs = window.findChild<Tabs *>();

        // Switch to BlackOnWhite (light) vs Solarized (dark) and verify both metadata and rendered terminal pixels.
        const auto centerBottomColor = [pane]() {
            const QImage img = pane->grab().toImage();
            return img.pixelColor(img.width() / 2, img.height() - 16);
        };
        page->setColorScheme(u"BlackOnWhite"_s);
        QCOMPARE(pane->colorScheme(), u"BlackOnWhite"_s);
        QCOMPARE(page->colorScheme(), u"BlackOnWhite"_s);
        QCOMPARE(tabs->tabSurfaceColor(0), Pane::findColorScheme(u"BlackOnWhite"_s).background);
        QTRY_VERIFY2(centerBottomColor().lightness() > 200, qPrintable(centerBottomColor().name()));

        page->setColorScheme(u"Solarized"_s);
        QCOMPARE(pane->colorScheme(), u"Solarized"_s);
        QCOMPARE(tabs->tabSurfaceColor(0), Pane::findColorScheme(u"Solarized"_s).background);
        QTRY_VERIFY2(centerBottomColor().lightness() < 80 && centerBottomColor().blue() > centerBottomColor().red() + 20,
                     qPrintable(centerBottomColor().name()));

        // A new split inherits the active pane's colour scheme and renders it too.
        page->split(Qt::Horizontal);
        QCOMPARE(page->panes().size(), 2);
        Pane *splitPane = page->current();
        QCOMPARE(splitPane->colorScheme(), u"Solarized"_s);
        QTRY_VERIFY2(splitPane->grab().toImage().pixelColor(splitPane->width() / 2, splitPane->height() - 16).blue()
                         > splitPane->grab().toImage().pixelColor(splitPane->width() / 2, splitPane->height() - 16).red() + 20,
                     qPrintable(splitPane->grab().toImage().pixelColor(splitPane->width() / 2, splitPane->height() - 16).name()));

        // Resetting restores default / system theme.
        page->resetTheme();
        QVERIFY(page->colorScheme().isEmpty());
        QVERIFY(!page->backgroundColor().isValid());
        QVERIFY(!tabs->tabSurfaceColor(0).isValid());
        QTRY_VERIFY2(centerBottomColor().blue() <= centerBottomColor().red() + 10, qPrintable(centerBottomColor().name()));
    }

    void mergeTabsAndDetachSplits()
    {
        Window window({.folder = m_folder.path(), .program = {}, .profile = {}, .colorScheme = {}});
        window.addTab({.folder = m_folder.path(), .program = {}, .profile = {}, .colorScheme = {}});
        window.show();
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));

        Page *tabA = window.page(0);
        Page *tabB = window.page(1);
        Pane *paneA = tabA->current();
        Pane *paneB = tabB->current();
        QVERIFY(paneA && paneB);

        // Set a shell variable in Tab B so we can prove the exact live shell survives every move.
        QTRY_VERIFY(paneB->runningProgram().isEmpty());
        paneB->sendText(u"MERLON_LIVE_TOKEN=still_alive\n"_s);
        QTest::qWait(150);

        // 1. Move Tab B into Tab A by splitting the screen to the right.
        QVERIFY(Window::mergePageInto(&window, tabB, &window, tabA, paneA, Qt::RightEdge));
        QCOMPARE(window.count(), 1);
        QCOMPARE(window.current(), tabA);
        QCOMPARE(tabA->panes().size(), 2);
        QVERIFY(tabA->panes().contains(paneA));
        QVERIFY(tabA->panes().contains(paneB));
        QVERIFY(paneA->headerVisible() && paneB->headerVisible());
        QVERIFY(window.action(u"move-pane-to-tab"_s)->isEnabled());
        QVERIFY(window.action(u"move-pane-to-window"_s)->isEnabled());

        // 2. Pop the split pane back out into its own tab.
        Page *poppedTab = window.movePaneToNewTab(tabA, paneB);
        QVERIFY(poppedTab);
        QCOMPARE(window.count(), 2);
        QCOMPARE(tabA->panes().size(), 1);
        QVERIFY(!paneA->headerVisible());
        QCOMPARE(poppedTab->panes().size(), 1);
        QCOMPARE(poppedTab->current(), paneB);
        QVERIFY(!paneB->headerVisible());

        // 3. Merge again (splitting down) and pop that split directly into a new window.
        QVERIFY(Window::mergePageInto(&window, poppedTab, &window, tabA, paneA, Qt::BottomEdge));
        QCOMPARE(window.count(), 1);
        QCOMPARE(tabA->panes().size(), 2);

        QPointer<Window> newWindow = window.movePaneToNewWindow(tabA, paneB);
        QVERIFY(newWindow);
        QCOMPARE(tabA->panes().size(), 1);
        QCOMPARE(newWindow->count(), 1);
        QCOMPARE(newWindow->current()->current(), paneB);
        QVERIFY(!paneB->headerVisible());

        // Prove the exact live shell in paneB survived tab->split->tab->split->newWindow!
        const QString proofPath = m_folder.filePath(u"proof.txt"_s);
        paneB->sendText(u"printf '%s' \"$MERLON_LIVE_TOKEN\" > '%1'\n"_s.arg(proofPath));
        QFile proof(proofPath);
        QTRY_VERIFY(proof.size() > 0);
        QVERIFY(proof.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromLocal8Bit(proof.readAll()), u"still_alive"_s);

        // 4. Move the tab from newWindow back into window as a split — newWindow closes automatically.
        QVERIFY(Window::mergePageInto(newWindow, newWindow->current(), &window, tabA, paneA, Qt::LeftEdge));
        QCOMPARE(tabA->panes().size(), 2);
        QTRY_VERIFY(!newWindow || !newWindow->isVisible());
    }

    void mergeMultiPaneTab()
    {
        Window window({.folder = m_folder.path(), .program = {}, .profile = {}, .colorScheme = {}});
        window.addTab({.folder = m_folder.path(), .program = {}, .profile = {}, .colorScheme = {}});
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        Page *tabA = window.page(0);
        Page *tabB = window.page(1);
        tabB->split(Qt::Vertical);
        QCOMPARE(tabB->panes().size(), 2);

        // Merging a multi-pane tab preserves all of its panes in the target tab.
        QVERIFY(Window::mergePageInto(&window, tabB, &window, tabA, tabA->current(), Qt::RightEdge));
        QCOMPARE(window.count(), 1);
        QCOMPARE(tabA->panes().size(), 3);
    }

    void runningProgram()
    {
        Window window({.folder = m_folder.path(), .program = {u"/bin/sleep"_s, u"60"_s}, .profile = {}, .colorScheme = {}});
        window.show();
        QTest::qWait(500);
        // It is what the terminal was opened for, so there is no shell to go back to.
        QCOMPARE(window.count(), 1);

        window.addTab({.folder = m_folder.path(), .program = {}, .profile = {}, .colorScheme = {}});
        Pane *pane = window.current()->current();
        QVERIFY(pane->runningProgram().isEmpty());
        pane->sendText(u"sleep 60\n"_s);
        QTRY_COMPARE(pane->runningProgram(), u"sleep"_s);
    }

    /** The tabs are narrower when there are many, and always leave room for the rest of the bar. */
    void manyTabs()
    {
        Window window({.folder = m_folder.path(), .program = {}, .profile = {}, .colorScheme = {}});
        window.resize(800, 500);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const auto *tabs = window.findChild<Tabs *>();
        const int one = tabs->tabRect(0).width();
        for (int i = 0; i < 4; ++i) {
            window.addTab({.folder = m_folder.path(), .program = {}, .profile = {}, .colorScheme = {}});
        }
        QCoreApplication::processEvents();
        QVERIFY(tabs->tabRect(0).width() < one);
        const auto *close = window.findChildren<CaptionButton *>().last();
        QVERIFY(tabs->geometry().right() < close->geometry().left() - 100);
        QCOMPARE(close->geometry().right(), close->parentWidget()->rect().right());
    }

    void everyShortcutIsOne()
    {
        Window window({.folder = m_folder.path(), .program = {}, .profile = {}, .colorScheme = {}});
        QStringList seen;
        for (const QAction *action : window.actions()) {
            for (const QKeySequence &keys : action->shortcuts()) {
                QVERIFY2(!seen.contains(keys.toString()), qPrintable(keys.toString()));
                seen.append(keys.toString());
            }
        }
        QVERIFY(seen.size() > 15);
    }

private:
    QTemporaryDir m_folder;
};

QTEST_MAIN(WindowTest)
#include "windowtest.moc"
