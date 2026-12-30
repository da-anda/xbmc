/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// clang-format off
// python.h should always be included first before any other includes
#include <Python.h>
// clang-format on

#include "FileItem.h"
#include "FileItemList.h"
#include "filesystem/SpecialProtocol.h"
#include "interfaces/legacy/InfoTagMusic.h"
#include "interfaces/legacy/LanguageHook.h"
#include "interfaces/legacy/LibraryBackend.h"
#include "interfaces/legacy/Monitor.h"
#include "interfaces/python/AddonPythonInvoker.h"
#include "library/LibraryCategories.h"
#include "library/LibraryCredits.h"
#include "library/LibraryRelated.h"
#include "library/LibraryTotals.h"
#include "library/LibraryVariants.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryItemSource.h"
#include "music/tags/MusicInfoTag.h"
#include "video/VideoInfoTag.h"
#ifdef HAS_WEB_INTERFACE
#include "network/httprequesthandler/python/HTTPPythonWsgiInvoker.h"
#endif

#include <gtest/gtest.h>

#include <string>

namespace
{

// on failure the traceback goes to stderr
bool RunPy(const char* code)
{
  return PyRun_SimpleString(code) == 0;
}

class TestPythonBindings : public ::testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    CAddonPythonInvoker::GlobalInitializeModules();
#ifdef HAS_WEB_INTERFACE
    CHTTPPythonWsgiInvoker::GlobalInitializeModules();
#endif

    PyConfig config;
    PyConfig_InitPythonConfig(&config);
#if defined(TARGET_WINDOWS)
    // same stdlib location init_emu_environ hands the running app
    const std::string home = CSpecialProtocol::TranslatePath("special://xbmc/system/python");
    PyConfig_SetBytesString(&config, &config.home, home.c_str());
#endif
    const PyStatus status = Py_InitializeFromConfig(&config);
    PyConfig_Clear(&config);

    // a failed init leaves no usable interpreter; the tests skip rather than run in that process state
    s_pythonUp = !PyStatus_Exception(status);
    // first import must run in the main interpreter: the binding types are created once per process and the main interpreter is the one never destroyed
    // all of them are imported, as the XBPython constructor does: they share template functions, each of which needs the module that the linker took it from
    if (s_pythonUp)
      s_mainImportOk =
          RunPy("import xbmc, xbmcgui, xbmcplugin, xbmcaddon, xbmcvfs, xbmcdrm, kodilibrary\n"
#ifdef HAS_WEB_INTERFACE
                "import xbmcwsgi\n"
#endif
          );
  }

  // no TearDownTestSuite: Py_Finalize would destroy the process-wide binding types
  static bool s_pythonUp;
  static bool s_mainImportOk;
};

bool TestPythonBindings::s_pythonUp = false;
bool TestPythonBindings::s_mainImportOk = false;

TEST_F(TestPythonBindings, ImportModules)
{
  if (!s_pythonUp)
    GTEST_SKIP() << "python runtime not initialized";
  EXPECT_TRUE(s_mainImportOk);
}

// there is no window system in this environment, so every object a test calls methods on must be offscreen
TEST_F(TestPythonBindings, DirectConstructWithKwargs)
{
  if (!s_pythonUp)
    GTEST_SKIP() << "python runtime not initialized";
  ASSERT_TRUE(s_mainImportOk);
  EXPECT_TRUE(RunPy(R"py(
import xbmcgui
li = xbmcgui.ListItem('direct', offscreen=True)
assert li.getLabel() == 'direct', li.getLabel()
)py"));
}

// construction happens in tp_new, which drops keyword arguments when retrying for a subclass, so offscreen must be positional here
TEST_F(TestPythonBindings, SubclassExtraKwargs)
{
  if (!s_pythonUp)
    GTEST_SKIP() << "python runtime not initialized";
  ASSERT_TRUE(s_mainImportOk);
  EXPECT_TRUE(RunPy(R"py(
import xbmcgui
class Item(xbmcgui.ListItem):
    def __init__(self, label, label2, path, offscreen, extra=None):
        super().__init__(label, label2, path, offscreen)
        self.extra = extra
li = Item('sub', '', '', True, extra=7)
assert li.getLabel() == 'sub', li.getLabel()
assert li.extra == 7
)py"));
}

// a class defined in Python sets its own class attributes; the wrapped types still refuse them
TEST_F(TestPythonBindings, SubclassSetsClassAttributes)
{
#if PY_VERSION_HEX < 0x030A0000
  GTEST_SKIP() << "the wrapped types are told apart by Py_TPFLAGS_IMMUTABLETYPE, which is 3.10+";
#else
  if (!s_pythonUp)
    GTEST_SKIP() << "python runtime not initialized";
  ASSERT_TRUE(s_mainImportOk);
  EXPECT_TRUE(RunPy(R"py(
import xbmc
class Watcher(xbmc.Player):
    stops = 0
Watcher.stops += 1
Watcher.extra = 'set'
assert Watcher.stops == 1 and Watcher.extra == 'set'
try:
    xbmc.Player.stops = 1
except AttributeError:
    pass
else:
    raise AssertionError('xbmc.Player took a class attribute')
)py"));
#endif
}

// the service addon idiom: an __init__ that never calls super() must still yield a constructed C++ object
TEST_F(TestPythonBindings, SubclassNeverCallsSuper)
{
  if (!s_pythonUp)
    GTEST_SKIP() << "python runtime not initialized";
  ASSERT_TRUE(s_mainImportOk);
  EXPECT_TRUE(RunPy(R"py(
import xbmcgui
class A(xbmcgui.Action):
    def __init__(self):
        pass
a = A()
assert a.getId() == -1, a.getId()
)py"));
}

TEST_F(TestPythonBindings, NoneInsideContainers)
{
  if (!s_pythonUp)
    GTEST_SKIP() << "python runtime not initialized";
  ASSERT_TRUE(s_mainImportOk);
  EXPECT_TRUE(RunPy(R"py(
import xbmcgui
li = xbmcgui.ListItem('none-in-containers', '', '', True)

li.setArt({'thumb': 'a.png', 'poster': None})
assert li.getArt('thumb') == 'a.png', li.getArt('thumb')
assert li.getArt('poster') == '', repr(li.getArt('poster'))

li.setProperties({'alpha': '1', 'beta': None})
assert li.getProperty('beta') == '', repr(li.getProperty('beta'))

li.setCast([{'name': 'A', 'role': 'B', 'thumbnail': None}])
li.setInfo('video', {'title': 'x', 'plot': None})

li.getVideoInfoTag().setStudios(['a', None])
)py"));
}

TEST_F(TestPythonBindings, BytesAsString)
{
  if (!s_pythonUp)
    GTEST_SKIP() << "python runtime not initialized";
  ASSERT_TRUE(s_mainImportOk);
  EXPECT_TRUE(RunPy(R"py(
import pickle
import xbmcgui
li = xbmcgui.ListItem('bytes-as-string', '', '', True)

li.setProperty('ascii', b'plain')
assert li.getProperty('ascii') == 'plain', repr(li.getProperty('ascii'))

li.setProperty('utf8', 'caf\u00e9'.encode('utf-8'))
assert li.getProperty('utf8') == 'caf\u00e9', repr(li.getProperty('utf8'))

# What add-ons storing a pickle actually pass: protocol 0 is text, which
# Python 3 hands back as bytes
blob = pickle.dumps({'a': 1}, protocol=0)
li.setProperty('pickle', blob)
assert pickle.loads(li.getProperty('pickle').encode('utf-8')) == {'a': 1}

# As a dict value, which goes through the same conversion
li.setProperties({'alpha': '1', 'beta': b'two'})
assert li.getProperty('beta') == 'two', repr(li.getProperty('beta'))

# Bytes that are not text are refused rather than stored
try:
    li.setProperty('binary', b'\xff\xfe')
except TypeError:
    pass
else:
    raise AssertionError('binary bytes were accepted')
)py"));
}

TEST_F(TestPythonBindings, FileContextManager)
{
  if (!s_pythonUp)
    GTEST_SKIP() << "python runtime not initialized";
  ASSERT_TRUE(s_mainImportOk);
  EXPECT_TRUE(RunPy(R"py(
import xbmcvfs
p = 'special://temp/swig-ctx.txt'
with xbmcvfs.File(p, 'w') as f:
    f.write('hello')
with xbmcvfs.File(p) as f:
    assert f.read() == 'hello', repr(f.read())
xbmcvfs.delete(p)
)py"));
}

// an xbmc type passed through an xbmcgui-obtained object crosses the shared type table
TEST_F(TestPythonBindings, CrossModule)
{
  if (!s_pythonUp)
    GTEST_SKIP() << "python runtime not initialized";
  ASSERT_TRUE(s_mainImportOk);
  EXPECT_TRUE(RunPy(R"py(
import xbmc, xbmcgui
li = xbmcgui.ListItem('cast', '', '', True)
tag = li.getVideoInfoTag()
assert isinstance(tag, xbmc.InfoTagVideo)
tag.setCast([xbmc.Actor('a', 'lead'), xbmc.Actor('b')])
)py"));
}

// python owns each object in a returned list
TEST_F(TestPythonBindings, ListElementsAreOwned)
{
  if (!s_pythonUp)
    GTEST_SKIP() << "python runtime not initialized";
  ASSERT_TRUE(s_mainImportOk);
  EXPECT_TRUE(RunPy(R"py(
import xbmc, xbmcgui
li = xbmcgui.ListItem('owned', '', '', True)
tag = li.getVideoInfoTag()
assert tag.thisown
tag.setCast([xbmc.Actor('a', 'lead'), xbmc.Actor('b')])
actors = tag.getActors()
assert [a.getName() for a in actors] == ['a', 'b'], [a.getName() for a in actors]
assert all(a.thisown for a in actors), [a.thisown for a in actors]
del li, tag
assert actors[0].getRole() == 'lead', actors[0].getRole()
del actors
)py"));
}

// PyType_Ready mirrors tp_init into the class dict as a wrapper_descriptor; autodoc's constructor docstring injection replaces it with a method_descriptor that runs a second construction
TEST_F(TestPythonBindings, NoInitInjection)
{
  if (!s_pythonUp)
    GTEST_SKIP() << "python runtime not initialized";
  ASSERT_TRUE(s_mainImportOk);
  EXPECT_TRUE(RunPy(R"py(
import xbmc, xbmcaddon, xbmcdrm, xbmcgui, xbmcvfs
for cls in (xbmcgui.ListItem, xbmcgui.Action, xbmcgui.Window, xbmcgui.Dialog,
            xbmc.Actor, xbmcvfs.File, xbmcvfs.Stat, xbmcaddon.Addon,
            xbmcdrm.CryptoSession):
    kind = type(vars(cls)['__init__']).__name__
    assert kind == 'wrapper_descriptor', (cls, kind)
assert xbmcgui.ListItem.setLabel.__doc__
)py"));
}

// two live sub-interpreters: unpatched SWIG re-creates the builtin types per interpreter and repoints the process-wide clientdata (swig/swig#3535)
TEST_F(TestPythonBindings, TwoSubInterpreters)
{
  if (!s_pythonUp)
    GTEST_SKIP() << "python runtime not initialized";
  ASSERT_TRUE(s_mainImportOk);
  PyThreadState* mainState = PyThreadState_Get();

  PyThreadState* first = Py_NewInterpreter();
  ASSERT_NE(first, nullptr);
  EXPECT_TRUE(RunPy(R"py(
import xbmcgui
li = xbmcgui.ListItem('first', '', '', True)
assert li.getLabel() == 'first'
)py"));

  PyThreadState_Swap(mainState);
  PyThreadState* second = Py_NewInterpreter();
  ASSERT_NE(second, nullptr);
  EXPECT_TRUE(RunPy(R"py(
import xbmcgui
li = xbmcgui.ListItem('second', '', '', True)
assert li.getLabel() == 'second'
del li
)py"));
  Py_EndInterpreter(second);

  PyThreadState_Swap(first);
  EXPECT_TRUE(RunPy(R"py(
li2 = xbmcgui.ListItem('again', '', '', True)
assert li2.getLabel() == 'again'
assert type(li2) is type(li)
del li, li2
)py"));
  Py_EndInterpreter(first);

  PyThreadState_Swap(mainState);
  EXPECT_TRUE(RunPy(R"py(
import xbmcgui
assert xbmcgui.ListItem('main', '', '', True).getLabel() == 'main'
)py"));
}

// shared types must take process-wide method-cache tags; Player.__init__ consults the metatype first, so base and metatype count too (xbmc/xbmc#29309)
TEST_F(TestPythonBindings, SharedTypesImmutable)
{
#if PY_VERSION_HEX < 0x030A0000
  GTEST_SKIP() << "Py_TPFLAGS_IMMUTABLETYPE is 3.10+";
#else
  if (!s_pythonUp)
    GTEST_SKIP() << "python runtime not initialized";
  ASSERT_TRUE(s_mainImportOk);
  PyThreadState* mainState = PyThreadState_Get();

  PyThreadState* sub = Py_NewInterpreter();
  ASSERT_NE(sub, nullptr);
  EXPECT_TRUE(RunPy(R"py(
import xbmc, xbmcgui
IMMUTABLE = 1 << 8
for cls in (xbmc.Player, xbmc.Monitor, xbmcgui.WindowXMLDialog):
    for t in (type(cls), *cls.__mro__):
        assert t.__flags__ & IMMUTABLE, t
)py"));
  Py_EndInterpreter(sub);
  PyThreadState_Swap(mainState);
#endif
}

} // namespace

TEST_F(TestPythonBindings, LibraryBackend)
{
  if (!s_pythonUp)
    GTEST_SKIP() << "python runtime not initialized";
  ASSERT_TRUE(s_mainImportOk);
  EXPECT_TRUE(RunPy(R"py(
import kodilibrary, xbmc
item = kodilibrary.Item('m1', 'movie')
item.setTitle('A movie')
item.setBegan('1996-11-22')
item.setAdded('2020-01-02 03:04:05')
item.setRating('imdb', 7.6, 1000, True)
item.setProgress(1, '2024-05-01T20:00:00Z', 600.0, 6660.0)
item.setArt({'poster': 'http://server/poster.jpg'})
item.setTags(['borg'])
actor = kodilibrary.PersonLink('p1', 'Patrick Stewart', 'actor')
actor.setCharacter('Picard')
actor.setOrder(0)
item.addPerson(actor)
item.addHolder('set', 's1', 'Star Trek')
item.getMovie().setTagline('Resistance is futile')
item.addContentRating('PG-13', 'mpa', isDefault=True)
item.addContentRating('12', region='DE')
kodilibrary.Item('s1', 'tvshow').getTvShow().setTagline('Boldly go')
item.addVideoStream(xbmc.VideoStreamDetail(1920, 1080))
item.addAudioStream(xbmc.AudioStreamDetail(6, 'ac3', 'en'))
item.addSubtitleStream(xbmc.SubtitleStreamDetail('en'))
try:
    item.getEpisode()
    assert False, 'a movie has no episode metadata'
except Exception:
    pass
try:
    item.setBegan('22.11.1996')
    assert False, 'not a W3C date'
except Exception:
    pass
# a date of W3C's form Kodi can't keep is left out
item.setAdded('1601-01-01 00:00:00')
kodilibrary.Item('e1', 'episode').addHolder('season', 'se1', 'Season 1', 5, 1)
kodilibrary.Item('a1', 'artist').getPerson().setKind('group')
item.setCapabilities(['progress'])
item.setSource(kodilibrary.Source('s1', 'file', 'video/mp4'))
item.setExternalIds({'imdb': 'tt0117731', 'tmdb': '199'})
genre = kodilibrary.Category('genre', 'Drama')
genre.setId('g18')
genre.setExternalIds({'tmdb': '18'})
genre.setArt({'icon': 'http://server/drama.png'})
item.addCategory(genre)
assert genre.getType() == 'genre' and genre.getValue() == 'Drama'
item.setHasLinks('extra')
item.setHasLinks('item', 10, 4)
assert kodilibrary.Source('s2').getKind() == 'file'
assert kodilibrary.Source('s3', 'discimage').getKind() == 'discimage'

class Backend(kodilibrary.Backend):
    def __init__(self):
        self.listed = 0

    def list(self, request):
        request.refuse()

backend = Backend()
# only a library backend add-on's script can register
assert kodilibrary.register(backend, 'server.user') is False
# reports of an unregistered backend are dropped
backend.notifyChanged([kodilibrary.Reference('movie', 'm1')])
backend.notifyChanged([kodilibrary.Reference('movie', 'm1')], ['userrating'])
backend.notifyAdded([])
backend.notifyRemoved([kodilibrary.Reference('episode', 'e1')])
backend.notifyReplaced([(kodilibrary.Reference('movie', 'm1'), kodilibrary.Reference('movie', 'm2'))])
backend.notifyContentChanged('movies')
backend.notifyState(False)
backend.notifyAccessChanged()
)py"));
}

namespace
{
class CTestLanguageHook : public XBMCAddon::LanguageHook
{
public:
  long GetInvokerId() override { return 7; }
  void RegisterPlayerCallback(IPlayerCallback*) override {}
  void UnregisterPlayerCallback(IPlayerCallback*) override {}
  // as XBPython does for a script told to stop before it made the monitor
  void RegisterMonitorCallback(XBMCAddon::xbmc::Monitor* monitor) override
  {
    m_invokerId = monitor->GetInvokerId();
    monitor->AbortNotify();
  }
  void UnregisterMonitorCallback(XBMCAddon::xbmc::Monitor*) override {}
  bool WaitForEvent(CEvent&, unsigned int) override { return false; }

  long m_invokerId{-1};
};
} // namespace

TEST(TestLibraryBackendBinding, BackendReceivesTheAbortRequest)
{
  XBMCAddon::AddonClass::Ref<CTestLanguageHook> hook(new CTestLanguageHook);
  XBMCAddon::LanguageHook::SetLanguageHook(hook.get());
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Backend> backend(
      new XBMCAddon::kodilibrary::Backend);

  backend->serve();
  EXPECT_EQ(hook->m_invokerId, 7);
}

TEST(TestLibraryBackendBinding, AVideoItemShowsWhetherItIsWatched)
{
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> watched(
      new XBMCAddon::kodilibrary::Item("m1", "movie"));
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> unwatched(
      new XBMCAddon::kodilibrary::Item("m2", "movie"));
  watched->setProgress(2);
  unwatched->setProgress(0);

  EXPECT_EQ("OverlayWatched.png",
            watched->ToFileItem("library.backend.test/srv1")->GetOverlayImage());
  EXPECT_EQ("OverlayUnwatched.png",
            unwatched->ToFileItem("library.backend.test/srv1")->GetOverlayImage());
}

TEST(TestLibraryBackendBinding, AnItemKeepsATypeItsBackendDefines)
{
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> item(
      new XBMCAddon::kodilibrary::Item("h1", "x-homevideo"));

  const auto fileItem{item->ToFileItem("library.backend.test/srv1")};
  const auto reference{KODI::MEDIA::ReferenceOf(*fileItem)};
  ASSERT_TRUE(reference);
  EXPECT_EQ("x-homevideo", KODI::MEDIA::NameOf(reference->type));
  EXPECT_EQ("h1", reference->id);
}

TEST(TestLibraryBackendBinding, ARequestTellsTheDetailsWanted)
{
  KODI::LIBRARIES::ListRequest request;
  request.kind = KODI::LIBRARIES::Kind{KODI::MEDIA::TYPE::MOVIE};
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> base(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  EXPECT_TRUE(base->getDetails().empty());

  request.details = {KODI::LIBRARIES::Detail::PEOPLE, KODI::LIBRARIES::Detail::STREAM_DETAILS};
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> more(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  EXPECT_EQ((std::vector<std::string>{"people", "streamdetails"}), more->getDetails());
  EXPECT_FALSE(more->isDetailsOnly());

  request.detailsOnly = true;
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> only(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  EXPECT_TRUE(only->isDetailsOnly());
}

TEST(TestLibraryBackendBinding, AnItemGivesItsVariantsWhereTheyAreAskedFor)
{
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> movie(
      new XBMCAddon::kodilibrary::Item("m1", "movie"));
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> cut(
      new XBMCAddon::kodilibrary::Item("m1-dc", "movie"));
  XBMCAddon::Properties labels;
  labels.emplace("edition", "Director's Cut");
  labels.emplace("release", "Blu-ray Remux");
  cut->setLabels(labels);
  cut->setDefaultVariant(true);
  movie->addVariant(cut.get());
  EXPECT_TRUE(KODI::LIBRARIES::HasVariants(*movie->ToFileItem("library.backend.test/srv1")))
      << "an item with variants has the hint";

  KODI::LIBRARIES::ListRequest request;
  request.kind = KODI::LIBRARIES::Kind{KODI::MEDIA::TYPE::MOVIE};
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> plain(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  plain->addItem(movie.get());
  EXPECT_EQ(1u, plain->GetItems().size()) << "not asked for, they stay out";

  request.details = {KODI::LIBRARIES::Detail::VARIANTS};
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> asking(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  EXPECT_EQ(std::vector<std::string>{"variants"}, asking->getDetails());
  asking->addItem(movie.get());
  ASSERT_EQ(2u, asking->GetItems().size());
  const CFileItem& variant{*asking->GetItems()[1]};
  EXPECT_EQ("m1-dc", KODI::MEDIA::ReferenceOf(variant)->id);
  EXPECT_EQ("m1", KODI::LIBRARIES::VariantOf(variant));
  EXPECT_EQ(
      (KODI::LIBRARIES::VariantLabels{{"edition", "Director's Cut"}, {"release", "Blu-ray Remux"}}),
      KODI::LIBRARIES::LabelsOf(variant));
  EXPECT_TRUE(KODI::LIBRARIES::IsDefaultVariant(variant));

  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> alone(
      new XBMCAddon::kodilibrary::Item("m1-dc", "movie"));
  alone->setVariantOf("m1");
  EXPECT_EQ("m1", KODI::LIBRARIES::VariantOf(*alone->ToFileItem("library.backend.test/srv1")))
      << "a variant given on its own names its item";
}

TEST(TestLibraryBackendBinding, AValueAndAListingTellTheirTotals)
{
  KODI::LIBRARIES::ListRequest request;
  request.kind = KODI::LIBRARIES::Kind{KODI::LIBRARIES::Facet::PERSON};
  request.of = KODI::MEDIA::TYPE::MOVIE;
  request.details = {KODI::LIBRARIES::Detail::TOTAL};
  request.sorting.limitEnd = 1;
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> call(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  EXPECT_EQ(std::vector<std::string>{"total"}, call->getDetails());

  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> person(
      new XBMCAddon::kodilibrary::Item("p1", "person"));
  person->setTotal(9);
  call->addItem(person.get());
  call->setTotal(42);
  ASSERT_EQ(1u, call->GetItems().size());
  EXPECT_EQ(9, KODI::LIBRARIES::TotalOf(*call->GetItems()[0]));
  EXPECT_EQ(42, call->GetTotal());

  call->refuse();
  EXPECT_FALSE(call->GetTotal()) << "a refused request answers nothing";
}

TEST(TestLibraryBackendBinding, PeopleAndTheirItemsComeWithTheirCredit)
{
  KODI::LIBRARIES::ListRequest request;
  request.kind = KODI::LIBRARIES::Kind{KODI::LIBRARIES::Facet::PERSON};
  request.of = KODI::MEDIA::TYPE::MOVIE;
  request.parent =
      KODI::LIBRARIES::Node{{"library.backend.test/srv1", KODI::MEDIA::TYPE::MOVIE, "m1"},
                            KODI::LIBRARIES::Kind{KODI::MEDIA::TYPE::MOVIE}};
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> cast(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> person(
      new XBMCAddon::kodilibrary::Item("p1", "person"));
  EXPECT_THROW(cast->addItem(person.get()), XBMCAddon::WrongTypeException);
  cast->addCredited(person.get(), "actor", "Captain Picard", 0);
  cast->addCredited(person.get(), "director");
  ASSERT_EQ(2u, cast->GetItems().size());
  EXPECT_EQ((KODI::LIBRARIES::Credit{"actor", "Captain Picard", 0}),
            KODI::LIBRARIES::CreditOf(*cast->GetItems()[0]));
  EXPECT_EQ((KODI::LIBRARIES::Credit{"director", "", -1}),
            KODI::LIBRARIES::CreditOf(*cast->GetItems()[1]));

  // A person's items in a role, with a node in another role left out
  request.kind = KODI::LIBRARIES::Kind{KODI::MEDIA::TYPE::MOVIE};
  request.parent =
      KODI::LIBRARIES::Node{{"library.backend.test/srv1", KODI::MEDIA::TYPE::PERSON, "p1"},
                            KODI::LIBRARIES::Kind{KODI::LIBRARIES::Facet::PERSON, "actor"}};
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> filmography(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> movie(
      new XBMCAddon::kodilibrary::Item("m1", "movie"));
  filmography->addCredited(movie.get(), "actor", "Captain Picard");
  filmography->addCredited(movie.get(), "director");
  ASSERT_EQ(1u, filmography->GetItems().size());
  EXPECT_EQ("Captain Picard", KODI::LIBRARIES::CreditOf(*filmography->GetItems()[0])->label);

  request.parent.reset();
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> movies(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  EXPECT_THROW(movies->addCredited(movie.get(), "actor"), XBMCAddon::WrongTypeException);
}

TEST(TestLibraryBackendBinding, ARequestOfVariantLabelsTellsTheirType)
{
  KODI::LIBRARIES::ListRequest request;
  request.kind = KODI::LIBRARIES::Kind{KODI::LIBRARIES::Facet::VARIANT, "edition"};
  request.of = KODI::MEDIA::TYPE::MOVIE;
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> labels(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  EXPECT_EQ("variant", labels->getKind());
  EXPECT_EQ("edition", labels->getLabelType());
  EXPECT_EQ("", labels->getRole());

  request.kind = KODI::LIBRARIES::Kind{KODI::MEDIA::TYPE::MOVIE};
  request.parent = KODI::LIBRARIES::Node{
      {"library.backend.test/srv1", KODI::MEDIA::TYPE::NONE, "Director's Cut"},
      KODI::LIBRARIES::Kind{KODI::LIBRARIES::Facet::VARIANT, "edition"}};
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> labelled(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Reference> parent(labelled->getParent());
  EXPECT_EQ("variant", parent->getType());
  EXPECT_EQ("Director's Cut", parent->getId());
  EXPECT_EQ("edition", parent->getLabelType());
  EXPECT_EQ("", labelled->getLabelType());
}

TEST(TestLibraryBackendBinding, AListingOfExtrasIsAnsweredWithLinkedItems)
{
  KODI::LIBRARIES::ListRequest request;
  request.kind = KODI::LIBRARIES::Kind{KODI::MEDIA::TYPE::EXTRA};
  request.of = KODI::MEDIA::TYPE::EXTRA;
  request.parent =
      KODI::LIBRARIES::Node{{"library.backend.test/srv1", KODI::MEDIA::TYPE::MOVIE, "m1"},
                            KODI::LIBRARIES::Kind{KODI::MEDIA::TYPE::MOVIE}};
  request.relation = KODI::LIBRARIES::Relation{true, "trailer"};
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> call(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  EXPECT_EQ("extra", call->getKind());
  EXPECT_EQ("extra", call->getRelation());
  EXPECT_EQ("trailer", call->getRelatedType());
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Reference> parent(call->getParent());
  EXPECT_EQ("movie", parent->getType());
  EXPECT_EQ("m1", parent->getId());

  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> trailer(
      new XBMCAddon::kodilibrary::Item("t1", "extra"));
  EXPECT_THROW(call->addItem(trailer.get()), XbmcCommons::Exception)
      << "extras are answered with their related type";
  call->addRelated(trailer.get(), "trailer", 2);
  ASSERT_EQ(1u, call->GetItems().size());
  const CFileItem& item{*call->GetItems()[0]};
  EXPECT_EQ("trailer", KODI::LIBRARIES::RelatedTypeOf(item));
  EXPECT_TRUE(item.HasVideoInfoTag()) << "an extra is shown as a video, whatever its media";

  request.kind = KODI::LIBRARIES::Kind{};
  request.of = KODI::MEDIA::TYPE::NONE;
  request.relation = KODI::LIBRARIES::Relation{false};
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> related(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  EXPECT_EQ("", related->getKind());
  EXPECT_EQ("related", related->getRelation());
  EXPECT_EQ("", related->getRelatedType());

  request.relation.reset();
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> children(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  EXPECT_EQ("", children->getRelation());
}

TEST(TestLibraryBackendBinding, AnItemTellsWhetherItHasExtrasOrRelatedItems)
{
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> movie(
      new XBMCAddon::kodilibrary::Item("m1", "movie"));
  movie->setHasLinks("extra");
  movie->setHasLinks("related");
  const std::shared_ptr<CFileItem> item{movie->ToFileItem("library.backend.test/srv1")};
  EXPECT_TRUE(KODI::LIBRARIES::HasExtras(*item));
  EXPECT_TRUE(KODI::LIBRARIES::HasRelated(*item));
}

TEST(TestLibraryBackendBinding, AnItemNamesItsHoldersAndPeople)
{
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> episode(
      new XBMCAddon::kodilibrary::Item("e1", "episode"));
  episode->setTitle("The Best of Both Worlds");
  episode->addHolder("season", "se3", "Season 3", 26, 3);
  episode->addHolder("tvshow", "tng", "Star Trek: TNG");
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::PersonLink> director(
      new XBMCAddon::kodilibrary::PersonLink("p1", "Cliff Bole", "director"));
  episode->addPerson(director.get());
  episode->addContentRating("TV-PG", "", "US");
  episode->setAdded("1601-01-01 00:00:00");

  const auto item{episode->ToFileItem("library.backend.test/srv1")};
  EXPECT_EQ("The Best of Both Worlds", item->GetLabel());
  const CVideoInfoTag& tag{*item->GetVideoInfoTag()};
  EXPECT_EQ(3, tag.m_iSeason);
  EXPECT_EQ(26, tag.m_iEpisode);
  EXPECT_EQ("Star Trek: TNG", tag.m_strShowTitle);
  EXPECT_EQ(std::vector<std::string>{"Cliff Bole"}, tag.m_director);
  EXPECT_EQ("TV-PG", tag.m_strMPAARating);
  EXPECT_EQ("US", KODI::LIBRARIES::ContentRatingsOf(*item).at(0).region);
  EXPECT_FALSE(episode->ToRecord("library.backend.test/srv1").common.added)
      << "a date Kodi can't keep is left out";
  EXPECT_EQ("library.backend.test/srv1",
            episode->ToRecord("library.backend.test/srv1").links[0].to.backend)
      << "the nodes it links to are its backend's";
}

TEST(TestLibraryBackendBinding, APersonAsParentTellsTheRoleNarrowingItsItems)
{
  KODI::LIBRARIES::ListRequest request;
  request.kind = KODI::LIBRARIES::Kind{KODI::MEDIA::TYPE::MOVIE};
  request.of = KODI::MEDIA::TYPE::MOVIE;
  request.parent =
      KODI::LIBRARIES::Node{{"library.backend.test/srv1", KODI::MEDIA::TYPE::PERSON, "p1"},
                            KODI::LIBRARIES::Kind{KODI::LIBRARIES::Facet::PERSON, "director"}};
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> directed(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Reference> person(directed->getParent());
  EXPECT_EQ("person", person->getType());
  EXPECT_EQ("p1", person->getId());
  EXPECT_EQ("director", person->getRole());
  EXPECT_EQ("", person->getLabelType());

  request.parent->kind.subtype.clear();
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> credited(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Reference> anyRole(credited->getParent());
  EXPECT_EQ("", anyRole->getRole()) << "any role";
}

TEST(TestLibraryBackendBinding, ARequestTellsTheIdsOfTheItemsItAsksFor)
{
  KODI::LIBRARIES::ListRequest request;
  request.kind = KODI::LIBRARIES::Kind{KODI::MEDIA::TYPE::MOVIE};
  request.ids = {"m1", "m2"};
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> python(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));

  EXPECT_EQ((std::vector<std::string>{"m1", "m2"}), python->getIds());
}

namespace
{
class CItemBackend : public XBMCAddon::kodilibrary::Backend
{
public:
  void getItem(XBMCAddon::kodilibrary::ItemRequest* request) override
  {
    XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Reference> reference(
        request->getReference());
    XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> item(
        new XBMCAddon::kodilibrary::Item(reference->getId(), reference->getType()));
    request->setItem(item.get());
  }
};

std::shared_ptr<CFileItem> ItemFrom(XBMCAddon::kodilibrary::Backend& backend)
{
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ItemRequest> request(
      new XBMCAddon::kodilibrary::ItemRequest(
          {"library.backend.test/srv1", KODI::MEDIA::TYPE::MOVIE, "m1"},
          "library.backend.test/srv1"));
  backend.CallGetItem(request.get());
  return request->GetItem();
}
} // namespace

TEST(TestLibraryBackendBinding, AnItemRequestIsAnsweredWithTheItem)
{
  XBMCAddon::AddonClass::Ref<CItemBackend> backend(new CItemBackend);
  const auto item{ItemFrom(*backend)};
  ASSERT_TRUE(item);
  const auto reference{KODI::MEDIA::ReferenceOf(*item)};
  ASSERT_TRUE(reference);
  EXPECT_EQ("m1", reference->id);
  EXPECT_EQ("library.backend.test/srv1", reference->backend);

  // Without an override every request is refused
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Backend> plain(
      new XBMCAddon::kodilibrary::Backend);
  EXPECT_FALSE(ItemFrom(*plain));
}

TEST(TestLibraryBackendBinding, AnItemRequestTellsTheDetailsWanted)
{
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ItemRequest> item(
      new XBMCAddon::kodilibrary::ItemRequest(
          {"library.backend.test/srv1", KODI::MEDIA::TYPE::MOVIE, "m1"},
          "library.backend.test/srv1", {KODI::LIBRARIES::Detail::EXTERNAL_IDS}));
  EXPECT_EQ((std::vector<std::string>{"externalids"}), item->getDetails());
}

TEST(TestLibraryBackendBinding, ItemChangesTellWhatChanged)
{
  KODI::LIBRARIES::ItemChanges changes;
  changes.playCount = 2;
  changes.resume = {{0.0, 0.0}};
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ItemChanges> python(
      new XBMCAddon::kodilibrary::ItemChanges(changes));

  EXPECT_TRUE(python->hasPlayCount());
  EXPECT_EQ(2, python->getPlayCount());
  EXPECT_FALSE(python->hasLastPlayed());
  EXPECT_TRUE(python->hasResumePoint());
  EXPECT_EQ(0.0, python->getResumePosition());
  EXPECT_FALSE(python->hasUserRating());
}

TEST(TestLibraryBackendBinding, ItemChangesTellTheUserRating)
{
  KODI::LIBRARIES::ItemChanges changes;
  changes.userRating = 7;
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ItemChanges> python(
      new XBMCAddon::kodilibrary::ItemChanges(changes));

  EXPECT_TRUE(python->hasUserRating());
  EXPECT_EQ(7, python->getUserRating());
  EXPECT_FALSE(python->hasPlayCount());
}

TEST(TestLibraryBackendBinding, ItemChangesTellTheChosenArt)
{
  KODI::LIBRARIES::ItemChanges changes;
  changes.art.emplace("poster", KODI::LIBRARIES::ItemChanges::Art{"http://server/p.jpg"});
  changes.art.emplace("fanart", KODI::LIBRARIES::ItemChanges::Art{});
  changes.art.emplace("clearlogo", KODI::LIBRARIES::ItemChanges::Art{"/pictures/logo.png", true});
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ItemChanges> python(
      new XBMCAddon::kodilibrary::ItemChanges(changes));

  EXPECT_EQ((std::vector<std::string>{"clearlogo", "fanart", "poster"}), python->getArtTypes());
  EXPECT_EQ("http://server/p.jpg", python->getArt("poster"));
  EXPECT_FALSE(python->isArtFile("poster"));
  EXPECT_EQ("", python->getArt("fanart"));
  EXPECT_EQ("/pictures/logo.png", python->getArt("clearlogo"));
  EXPECT_TRUE(python->isArtFile("clearlogo"));
  EXPECT_FALSE(python->hasTitle());
}

TEST(TestLibraryBackendBinding, ItemChangesTellTheTitles)
{
  KODI::LIBRARIES::ItemChanges changes;
  changes.sortTitle = "Title, The";
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ItemChanges> python(
      new XBMCAddon::kodilibrary::ItemChanges(changes));

  EXPECT_FALSE(python->hasTitle());
  EXPECT_TRUE(python->hasSortTitle());
  EXPECT_EQ("Title, The", python->getSortTitle());
}

TEST(TestLibraryBackendBinding, AnArtRequestTakesImagesAndFolders)
{
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ArtRequest> request(
      new XBMCAddon::kodilibrary::ArtRequest({"p/i", KODI::MEDIA::TYPE::MOVIE, "m1"}, "poster",
                                             "tmdb"));
  EXPECT_EQ("tmdb", request->getFolder());
  request->addImage("http://server/p1.jpg");
  request->addImage("http://server/p2.jpg", "Original");
  request->addFolder("fanarttv", "fanart.tv", "http://server/logo.png");
  request->addImage("");

  CFileItemList choices;
  request->GetChoices(choices);
  ASSERT_EQ(3, choices.Size());
  EXPECT_EQ("http://server/p1.jpg", choices[0]->GetPath());
  EXPECT_FALSE(choices[0]->IsFolder());
  EXPECT_EQ("", choices[0]->GetLabel());
  EXPECT_EQ("Original", choices[1]->GetLabel());
  EXPECT_EQ("fanarttv", choices[2]->GetPath());
  EXPECT_TRUE(choices[2]->IsFolder());
  EXPECT_EQ("fanart.tv", choices[2]->GetLabel());
  EXPECT_EQ("http://server/logo.png", choices[2]->GetArt("thumb"));
}

namespace
{
class CResolvingBackend : public XBMCAddon::kodilibrary::Backend
{
public:
  void resolveSource(XBMCAddon::kodilibrary::SourceRequest* request) override
  {
    XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Reference> reference(
        request->getReference());
    XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::PlaybackOption> path(
        new XBMCAddon::kodilibrary::PlaybackOption("/srv/media/" + reference->getId() + ".mkv"));
    path->setPlayMethod("directpath");
    request->addPlaybackOption(path.get());
    XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::PlaybackOption> stream(
        new XBMCAddon::kodilibrary::PlaybackOption("http://server/" + reference->getId() + "/" +
                                                   request->getSourceId()));
    XBMCAddon::Properties headers;
    headers.emplace("Authorization", "Token abc");
    stream->setHeaders(headers);
    stream->setPlayMethod("no such method");
    request->addPlaybackOption(stream.get());
  }
};

std::vector<KODI::LIBRARIES::PlaybackOption> ResolvedBy(XBMCAddon::kodilibrary::Backend& backend)
{
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::SourceRequest> request(
      new XBMCAddon::kodilibrary::SourceRequest(
          {"library.backend.test/srv1", KODI::MEDIA::TYPE::MOVIE, "m1"}, "s1"));
  backend.CallResolveSource(request.get());
  return request->GetOptions();
}
} // namespace

TEST(TestLibraryBackendBinding, ASourceIsResolvedByItsBackend)
{
  XBMCAddon::AddonClass::Ref<CResolvingBackend> backend(new CResolvingBackend);
  const auto options{ResolvedBy(*backend)};
  ASSERT_EQ(2u, options.size()) << "in the order the backend gave them";
  EXPECT_EQ("/srv/media/m1.mkv", options[0].url);
  EXPECT_EQ(KODI::LIBRARIES::PlayMethod::DIRECT_PATH, options[0].method);
  EXPECT_EQ("http://server/m1/s1", options[1].url);
  EXPECT_EQ("Token abc", options[1].headers.at("Authorization"));
  EXPECT_EQ(KODI::LIBRARIES::PlayMethod::DIRECT_PLAY, options[1].method)
      << "an unknown play method keeps the default";

  // Without an override its items can't be played
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Backend> plain(
      new XBMCAddon::kodilibrary::Backend);
  EXPECT_TRUE(ResolvedBy(*plain).empty());
}

TEST(TestLibraryBackendBinding, AnItemIsPlayedFromTheSourceItWasGiven)
{
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> item(
      new XBMCAddon::kodilibrary::Item("m1", "movie"));
  EXPECT_FALSE(KODI::MEDIA::SourceOf(*item->ToFileItem("library.backend.test/srv1")));

  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Source> first(
      new XBMCAddon::kodilibrary::Source("s1", "discfolder", "video/mp2t"));
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Source> second(
      new XBMCAddon::kodilibrary::Source("s2"));
  item->setSource(first.get());
  EXPECT_EQ((KODI::MEDIA::ItemSource{"s1", KODI::MEDIA::SourceKind::DISC_FOLDER, "video/mp2t"}),
            KODI::MEDIA::SourceOf(*item->ToFileItem("library.backend.test/srv1")));
  item->setSource(second.get());
  EXPECT_EQ((KODI::MEDIA::ItemSource{"s2", KODI::MEDIA::SourceKind::FILE, ""}),
            KODI::MEDIA::SourceOf(*item->ToFileItem("library.backend.test/srv1")))
      << "a later source replaces it";
}

TEST(TestLibraryBackendBinding, AnItemKeepsItsExternalIds)
{
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> item(
      new XBMCAddon::kodilibrary::Item("p1", "x-photo"));
  XBMCAddon::Properties ids;
  ids.emplace("tmdb", "199");
  ids.emplace("imdb", "");
  item->setExternalIds(ids);
  EXPECT_EQ((KODI::MEDIA::ExternalIds{{"tmdb", "199"}}),
            KODI::MEDIA::ExternalIdsOf(*item->ToFileItem("library.backend.test/srv1")));
}

namespace
{
class CDescribingBackend : public XBMCAddon::kodilibrary::Backend
{
public:
  void describeAccess(XBMCAddon::kodilibrary::AccessRequest* request) override
  {
    request->setBaseUrl("https://server:8096/");
    XBMCAddon::Properties query;
    query.emplace("api_key", "k1");
    request->setQuery(query);
  }
};

std::optional<KODI::LIBRARIES::Access> DescribedBy(XBMCAddon::kodilibrary::Backend& backend)
{
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::AccessRequest> request(
      new XBMCAddon::kodilibrary::AccessRequest());
  backend.CallDescribeAccess(request.get());
  return request->GetAccess();
}
} // namespace

TEST(TestLibraryBackendBinding, ABackendDescribesHowItsServerIsReached)
{
  XBMCAddon::AddonClass::Ref<CDescribingBackend> backend(new CDescribingBackend);
  EXPECT_EQ((KODI::LIBRARIES::Access{"https://server:8096/", {{"api_key", "k1"}}, {}}),
            DescribedBy(*backend));

  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Backend> plain(
      new XBMCAddon::kodilibrary::Backend);
  EXPECT_FALSE(DescribedBy(*plain));
}

TEST(TestInfoTagMusicBinding, AMusicItemTakesTheDateItWasAdded)
{
  MUSIC_INFO::CMusicInfoTag tag;
  XBMCAddon::xbmc::InfoTagMusic::setDateAddedRaw(&tag, "2026-12-01 20:15:00");
  EXPECT_EQ("2026-12-01 20:15:00", tag.GetDateAdded().GetAsDBDateTime());
}

TEST(TestLibraryBackendBinding, AnItemsCategoriesFillItsTagAndKeepTheirIds)
{
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Item> movie(
      new XBMCAddon::kodilibrary::Item("m1", "movie"));
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Category> genre(
      new XBMCAddon::kodilibrary::Category("genre", "Science Fiction"));
  genre->setId("g878");
  XBMCAddon::Properties ids;
  ids.emplace("tmdb", "878");
  genre->setExternalIds(ids);
  movie->addCategory(genre.get());
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Category> mood(
      new XBMCAddon::kodilibrary::Category("mood", "Calm"));
  movie->addCategory(mood.get());

  const auto item{movie->ToFileItem("library.backend.test/srv1")};
  EXPECT_EQ(std::vector<std::string>{"Science Fiction"}, item->GetVideoInfoTag()->m_genre)
      << "categories of a type fill the tag's field";
  const KODI::LIBRARIES::Categories categories{KODI::LIBRARIES::CategoriesOf(*item)};
  ASSERT_EQ(1u, categories.size()) << "movies carry no moods";
  EXPECT_EQ((KODI::LIBRARIES::Category{"genre", "Science Fiction", "g878", {{"tmdb", "878"}}, {}}),
            categories[0]);
}

TEST(TestLibraryBackendBinding, ACategoryListingIsAnsweredWithValues)
{
  KODI::LIBRARIES::ListRequest request;
  request.kind = KODI::LIBRARIES::Kind{KODI::LIBRARIES::Facet::CATEGORY, "genre"};
  request.of = KODI::MEDIA::TYPE::MOVIE;
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> call(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  EXPECT_EQ("category", call->getKind());
  EXPECT_EQ("genre", call->getCategoryType());

  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Category> drama(
      new XBMCAddon::kodilibrary::Category("genre", "Drama"));
  drama->setId("g18");
  drama->setTotal(3);
  call->addCategory(drama.get());
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Category> noId(
      new XBMCAddon::kodilibrary::Category("genre", "Comedy"));
  call->addCategory(noId.get());
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Category> studio(
      new XBMCAddon::kodilibrary::Category("studio", "Paramount"));
  call->addCategory(studio.get());

  ASSERT_EQ(2u, call->GetItems().size()) << "a studio isn't a genre";
  EXPECT_EQ("Drama", call->GetItems()[0]->GetLabel());
  EXPECT_EQ("g18", KODI::MEDIA::ReferenceOf(*call->GetItems()[0])->id);
  EXPECT_EQ(3, KODI::LIBRARIES::TotalOf(*call->GetItems()[0]));
  EXPECT_EQ("Comedy", KODI::MEDIA::ReferenceOf(*call->GetItems()[1])->id) << "by its text";

  request.kind = KODI::LIBRARIES::Kind{KODI::MEDIA::TYPE::MOVIE};
  request.parent =
      KODI::LIBRARIES::Node{{"library.backend.test/srv1", KODI::MEDIA::TYPE::NONE, "g18"},
                            KODI::LIBRARIES::Kind{KODI::LIBRARIES::Facet::CATEGORY, "genre"}};
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> ofDrama(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Reference> parent(ofDrama->getParent());
  EXPECT_EQ("category", parent->getType());
  EXPECT_EQ("genre", parent->getCategoryType());
  EXPECT_EQ("g18", parent->getId());
  EXPECT_EQ("", parent->getValue()) << "the backend's own value, by its id";

  request.parent =
      KODI::LIBRARIES::Node{{"", KODI::MEDIA::TYPE::NONE, "Drama"},
                            KODI::LIBRARIES::Kind{KODI::LIBRARIES::Facet::CATEGORY, "genre"},
                            {{"tmdb", "18"}}};
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::ListRequest> ofMerged(
      new XBMCAddon::kodilibrary::ListRequest(request, "library.backend.test/srv1"));
  XBMCAddon::AddonClass::Ref<XBMCAddon::kodilibrary::Reference> merged(ofMerged->getParent());
  EXPECT_EQ("", merged->getId()) << "a value of several backends has no id of this one";
  EXPECT_EQ("Drama", merged->getValue());
  EXPECT_EQ("18", merged->getExternalIds().at("tmdb"));
}
