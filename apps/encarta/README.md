# Encarta

An iPad-first, offline encyclopedia for emerging readers, written in the
spirit of the *Was ist Was* books: every topic starts from a question a child
would ask. The encyclopedia opens in the Specimen Cabinet. Choose **Rooms** to visit
the Clubhouse, Inventor’s Planetarium, Deep-Sea Station or the original
Explorer’s Study. Tap an exhibit to see its questions, or pull out a drawer
to find an activity. The ask box at the top takes a whole sentence (“I want to
know about the civil war”) and forgives small spelling slips. Below the room,
use the arrows to turn through pairs of wings. **Time Machine** sorts dated
events from oldest to newest; its card labels distinguish a whole period from
the particular event used to place the article. Other wings, including
**History** and **Language & Literature**, open subjects without an exhibit.
Each room opens the same collection and stamp passport.
The library is also a wall of illustrated questions or a bookshelf of illustrated
covers, filtered by category or search. Each article has a blue heading above
two columns that stack on upright screens. Each paragraph shares a page with
a picture, a surprising fact or something to try. Tap the red labels on the
barn owl to explore its features, or follow a frog from egg to adult.
Use the page buttons, swipe sideways or tap a page’s outer margin. Bookmarks on
the book's edge jump between questions. Search and reading work
without a connection. Articles with a recording show **Read aloud** in the
reader. The article follows the recording, turns the page with it, and marks
each spoken word. Use **Pause** and **Resume** to take a break, or **Stop** to
start over. Pull a desk drawer to open **My Passport**, play **Question Hunt**,
browse questions or visit the bookshelf. The hunt pairs a riddle with three
pictures. The passport has a stamp for every article.
A stamp is earned by picking the right picture or by reading an article to its
last spread. Stamps are kept in a small text file in the app's own folder
(`ENCARTA_DATA_DIR` overrides where). The app needs no account or service.

## Follow a trail

- In **Time Machine**, open the French Revolution card. Go back to return to the timeline, not to an unfiltered shelf.
- In the ask box, try **middle ages**. Compare the articles on castles and Kyivan Rus.
- Open **Language & Literature** using the wing arrows, then pick **A Name Painted on a Jar**. You can also find it from the bookshelf.

Reader illustrations and shelf thumbnails are bundled locally. [Media credits](MediaCredits.md) identifies each new image, its creator or editable drawing, the license and any changes. Article source links are for editors; they are not needed to read the book.

## Run it

Open `encarta.xcodeproj` in Xcode, select `encarta-ios`, and choose an iPad
simulator. Select a signing team in Xcode to run it on a physical iPad. To
regenerate the project from the repository root:

```sh
sh tools/xcode/generate.sh encarta --display-name Encarta
```

For the Make-based simulator build, desktop preview, and focused test:

```sh
make ios-run PROJECT=apps/encarta BUNDLE_ID=org.orca.encarta DISPLAY_NAME=Encarta DEVICE_TYPE=iPad
make unite
build/bin/orca apps/encarta
make test-encarta
# Fast editorial / asset checks without a window or engine build:
lua tests/test_encarta_content.lua
```

## Write another article

Follow the article voice in the repository's `AGENTS.md` (*Encarta: how to
write articles*).
For length and section structure, follow [Writing Encarta articles](WRITING.md):
each section answers its question in five to ten sentences, not two.

Write one Markdown file per article in `Content/<subject>/<id>.md`.
Start with [octopus.md](Content/Animals/octopus.md) for a picture with tappable
spots or [bats.md](Content/Animals/bats.md) for a section photo. Append the
relative path once to [index.txt](Content/index.txt). Keep IDs and order stable
for stamps, recordings, links and Question Hunt. Run `lua tests/test_encarta_content.lua`
from the repository root. No compiler, wiki server or network is needed.

[Article.lua](Scripts/Article.lua) reads a small Markdown subset. The opening
`---` block holds one plain `key: value` per line. Single-quote values containing a colon followed by a space.
Inside a quoted value, write two apostrophes for one.
Use `# Title`, a blank line and the cover question. Each `## Question?` starts
a section. Leave a blank line between paragraphs to turn the page. A single
line break becomes a space. Finish with `## Sources` and a bulleted list.
Use plain text in paragraphs. Inline formatting and HTML are unsupported.
The filename supplies the stable ID. The table below describes the reader fields.

Keep the layout in [Screens/Library.xml](Screens/Library.xml) and [Prefabs/](Prefabs/),
and the visual treatment in [Styles/app.css](Styles/app.css).

| Fields | What to write |
| --- | --- |
| `id`, `title`, `category`, `keywords` | Stable unique ID, visible topic metadata, and words a child might search for. A new category also needs a color in `package.lua`, category and chip styles and an icon in `Icons/`. Without an exhibit it appears as a wing below the room, styled by `.wing-<slug>`; to give it an exhibit instead, add its `Object_<slug>` button to `Prefabs/Study.xml` and register its area in each `Rooms/<room>/layout.lua` and in `Scripts/Study.lua` for the original study. Model the exhibit in `Tools/build_rooms.py` and rebuild the rooms as [the rooms guide](Rooms/README.md) describes; that also rewrites each `layout.lua`. |
| `subject` (optional) | The editorial shelf within the app room, e.g. **Fungi** in the Plants room. When omitted the shelf is named for the room. Children can find a shelf by name in search and see it in the reader breadcrumb. Only shelves with published original articles are included. |
| `question` | The cover question shown on the wall and the bookshelf, such as “Why is Mars red?”. |
| `cover` (optional) | A bundled cover path for the Questions overview and Bookshelf. Leave it out to reuse the article's illustration. If neither is supplied, the cover uses the category icon. |
| `sections` | The article body. Each section is a question heading followed by one or more paragraphs. Every paragraph gets its own spread, so keep a paragraph to what fits one page (about 75 words). Place `![Caption](../../Images/file.jpg)` below a heading for a section image. Use this for a picture or diagram that helps answer that question. |
| `wow`, `try` (optional, per section) | Use separate blocks starting with `> **Wow!**` and `> **Try this**`. They appear as cards on the question's last spread. Pick a detail from another spread of the question, so the card does not repeat the paragraph beside it. They are not narrated, so adding them keeps an existing recording valid. |
| `era` (optional) | Set both `year` and `era` in the header. The year (negative before the year 1) orders the Time Machine, and the label says when in a child’s words, such as “About 4,500 years ago”. |
| `image` | Place the Markdown image below the cover question. Opens every question that has no image of its own, and is the cover when there is no `cover`. An article may wait for its painting without one; its cover is then the category icon. |
| `spots` (optional, on an image) | Numbered points to tap on the picture: `- (0.25, 0.6) **Title** Text` on separate lines after the image, with `x` and `y` as fractions of the picture from its top-left corner. Keep to three or four, each on a part the text names. |
| `related` (optional) | The `id` of another article, offered as “See also” on the last spread. |
| `hunt` | The article's riddle for Question Hunt: `riddle` and `answer` in the header. The question must have this article as its only sensible answer among all the others; the fact is one sentence from the article that settles it. |
| `sources` | References for editorial review. The app never opens or fetches these URLs. |

Keep the reference index and editorial backlog in private Drive. If present in
a local checkout, `DK_CONTENTS.md` and `ARTICLES.md` are excluded from both
Git and the iOS app bundle (`.bundleignore` lists exact project-root names).
Record sources and license evidence for external pictures in [MediaCredits.md](MediaCredits.md).

### Illustrated questions

The opening pages of two questions follow the layouts in DK’s *Eyewitness
Encyclopedia of Nature 2.0*. Both use Encarta artwork. Choose a layout by
adding a title to the section image in Markdown.

- [Owl Eyes](Content/Animals/owls.md) uses `![Caption](../../Images/barn-owl.jpg "specimen")`.
  Use a 2:3 portrait on white. Add spots in order from top to bottom. Each
  point gets a line to a tappable label on the right. Keep names short and
  space the points far enough apart for fingers.
- [A Frog’s Three Ways to Breathe](Content/Animals/frogs.md) uses
  `![Caption](../../Images/common-frog.jpg "sequence")`. Below it, add at
  least two stages such as `- ![Tadpole](../../Images/tadpole.jpg) Gills take in oxygen.`
  The illustration leads on the left. Selecting a stage enlarges it below
  the explanation on the right. Write at least two paragraphs so the
  question’s closing activities have a separate page.

Keep artwork under [Images/](Images/). Except for specimen portraits, use
landscape 3:2 JPEGs at 1536×1024.
The library tiles load 768×512 copies from `Images/Thumbs/`; run
`Tools/make_thumbnails.sh` after adding or replacing artwork. Keep the main
subject near the middle for the bookshelf crop. The reader shows the whole
image so diagram labels stay in view. See [artwork prompts](Artwork.md) for
the painted illustrations and diagrams.

## Update a recording

A narrated article has a WAV recording, `Narration/<id>.wav`, and word
timings keyed by its ID in `Narration/Timings.lua`.
The generator reads the same Markdown through `Content/Articles.lua`.
The app checks the transcript before showing the Read aloud button. Regenerate
the recording after changing a heading or paragraph.

Run the generator on macOS with Python 3.12, `piper-tts==1.3.0`,
`pocketsphinx==5.0.4`, and the Kristin medium voice and adjacent ONNX config.
Download the voice from the [Kristin model and card](https://huggingface.co/rhasspy/piper-voices/tree/bae641d/en/en_US/kristin/medium).
The model card identifies LibriVox public-domain recordings as the dataset.
The model and tools are needed only to regenerate the audio.

```sh
python3 apps/encarta/Tools/generate_narration.py /path/to/en_US-kristin-medium.onnx
```

The generator records every article, and only moon, octopus and water are
bundled today. If piper reports a missing `espeak-ng-data/phontab` under a
build path, its install path is too long for espeak; install it in a shorter
folder.

## Design reference

[Microsoft’s Encarta guide](https://download.microsoft.com/documents/uk/athome/SM_Learn_5MinEncarta_F.pdf)
shows a searchable index, text with related links, and a separate area for
optional media. [Microsoft’s Encarta Kids announcement](https://news.microsoft.com/source/2004/07/07/microsoft-encarta-provides-fun-features-to-a-new-generation-of-students/)
describes a separate library of articles for children, with pictures, color,
and themed categories. This app keeps the searchable library and the
separate media area, and shapes each article as a series of questions for
children who are learning to read.

[The octopus illustration](Images/octopus.jpg) was created with built-in
ImageGen and encoded as a JPEG for the offline bundle.

> Create a single widescreen landscape hero illustration for a sophisticated
> offline kids encyclopedia iPad app, editorial natural history book
> illustration. Topic: a common octopus, one orange terracotta octopus with
> anatomically credible curving arms and visible pale suckers, close up in a
> rich very dark marine blue and teal rocky underwater habitat with a few
> small sea plants, light shafts filtered down from the top left, elegant
> bold graphic shapes, silkscreen texture and hand-painted edges, reminiscent
> of contemporary museum exhibit posters. Strong orange and cobalt color
> contrast. Compose the octopus in the middle-right with room around the
> subject so cropping to a wide banner works; fill the frame, no border, NO
> lettering, numbers, symbols, logos, or typography. Friendly and fascinating,
> neither cartoon mascot nor scary. Landscape 3:2.
