#!/usr/bin/env python3
"""
Machine translation of the ITK-SNAP user interface.

This script goes through the Qt translation files (GUI/Qt/Translations/
itksnap_<locale>.ts) and translates the strings that are marked as unfinished,
i.e., the ones that are new or changed since the last time. The translation is
done by an OpenAI model, with the instructions that are in INSTRUCTIONS below
(use --show-prompt to see them for a locale).

The .ts files should be brought up to date with the source code first, which
is what the update_translations target does. The auto_translate target in
CMakeLists.txt runs update_translations and then this script.

The OpenAI API key is read from the environment variable OPENAI_API_KEY, or
from the file given by --api-key-file.

Usage:
    translate_itksnap.py [--rootdir DIR] [--locales fr ja ...] [--model NAME]
                         [--dry-run] [--show-prompt]

Requires the openai and pydantic packages (not needed for --dry-run).
"""

import argparse
import json
import os
import re
import sys
import xml.etree.ElementTree as ET
from html.parser import HTMLParser

# Locales that ITK-SNAP is translated to. CMakeLists.txt passes its own list
DEFAULT_LOCALES = ['fr', 'ja', 'pt_BR', 'de', 'es', 'zh_CN']

# The OpenAI model used for translation, unless --model is given
DEFAULT_MODEL = 'gpt-5.5'

# Names of the languages, the way we want the model to hear them
LANGUAGE_NAMES = {
    'de': 'German',
    'es': 'Spanish',
    'fr': 'French',
    'ja': 'Japanese',
    'pt_BR': 'Brazilian Portuguese',
    'zh_CN': 'Simplified Chinese',
}

# The instructions for the model. This used to be a prompt stored on the OpenAI
# platform, but those are no longer supported, so the prompt lives here now
INSTRUCTIONS = """\
You translate the user interface of ITK-SNAP from English to {language} \
(Qt locale "{locale}"). ITK-SNAP is a desktop application for viewing 3D and \
4D medical images (MRI, CT and so on) and for segmenting anatomical structures \
in them, by hand and with semi-automatic and AI-based tools. Its users are \
researchers and clinicians in medical imaging.

The input is a JSON list of English strings. They are a batch of strings that \
come from one window or panel of the program: menu items, button and checkbox \
labels, tooltips, column headers, status and error messages. Translate every \
string in the batch.

Length matters. These strings are laid out in windows that were designed for \
the English text, and a translation that is much longer gets cut off or \
breaks the layout. Make each translation about as long as the original, and \
when there is more than one way to say something, take the shorter one. This \
is most important for short strings (labels, buttons, menu items). It is fine \
to drop articles and to use the abbreviations that software in {language} \
normally uses.

Stay in the technical register. Use the terms that medical imaging and image \
processing software uses in {language} (segmentation, voxel, overlay, \
crosshair, label, mesh, registration, and so on), and where people in the \
field just use the English word, keep the English word. Write the way a \
well-localized professional application does: concise and neutral, not chatty. \
Use the same term for the same thing in every string, and follow the usual \
conventions of {language} software for menus and buttons (for example, the \
infinitive or the imperative for commands, whichever is customary).

Do not translate:
- "ITK-SNAP" and the names of other programs, libraries, file formats, and \
algorithms (NIfTI, DICOM, Greedy, SAM2, nnInteractive and such);
- placeholders such as %1, %2, %n and %L1. Keep every one of them, exactly as \
written. You may move them to where the grammar of {language} needs them;
- keyboard keys and shortcuts (Ctrl, Shift, Alt), file names, paths, URLs and \
command-line options.

Keep what the program depends on:
- an ampersand marks the keyboard accelerator of a menu item or button \
("&File"). Keep one in the translation, before a letter that makes sense. In \
languages that do not use the Latin alphabet, follow the convention of putting \
the accelerator at the end in parentheses, as in "ファイル(&F)";
- keep "..." at the end, the colon at the end, and spaces and line breaks at \
the beginning and the end of a string;
- a string that is only a number, a symbol, a unit or a name is returned as \
it is.

Return one item for each input string, in the order of the input. In each \
item, "original" is the input string copied exactly, character for character, \
and "translated" is its translation. The same string may be in the batch more \
than once; return an item for each time. Do not merge, split, skip or add \
strings, and do not add explanations.
"""

# Where the API key is looked for if it is not given any other way
DEFAULT_API_KEY_FILE = '~/.private/openai_api_key_itksnap'


class Translation:
    """One string and its translation, as returned by the model"""

    def __init__(self, original, translated):
        self.original = original
        self.translated = translated


def make_client(api_key_file):
    """Create the OpenAI client, reading the API key from a file if needed"""
    try:
        import openai
    except ImportError:
        sys.exit('The openai package is not installed for this Python (%s).\n'
                 'Install it with "pip install openai pydantic", or point the CMake variable\n'
                 'SNAP_TRANSLATION_PYTHON to a Python that has it.' % sys.executable)

    if 'OPENAI_API_KEY' not in os.environ:
        fn = os.path.expanduser(api_key_file or DEFAULT_API_KEY_FILE)
        if not os.path.exists(fn):
            sys.exit('No OpenAI API key. Set OPENAI_API_KEY or pass --api-key-file '
                     '(looked for %s).' % fn)
        with open(fn, 'rt') as f:
            os.environ['OPENAI_API_KEY'] = f.read().strip()

    return openai.OpenAI()


def make_instructions(locale):
    """The instructions for the model, for one locale"""
    return INSTRUCTIONS.format(language=LANGUAGE_NAMES.get(locale, locale), locale=locale)


def translate_strings(client, model, locale, strings):
    """Translate a list of strings to the locale. Returns a list of Translation"""
    from pydantic import BaseModel

    class SingleTranslation(BaseModel):
        original: str
        translated: str

    class TranslationResponse(BaseModel):
        translations: list[SingleTranslation]

    response = client.responses.parse(
        model=model,
        instructions=make_instructions(locale),
        input=json.dumps(strings, ensure_ascii=False),
        text_format=TranslationResponse)

    if response.output_parsed is None:
        return None
    return [Translation(t.original, t.translated) for t in response.output_parsed.translations]


def is_rich_text(text):
    """Whether a string is rich text (has HTML tags), as opposed to plain text"""
    return re.search(r'<[a-zA-Z!/][^<>]*>', text) is not None


def escape_html_text(text):
    """
    Put the characters that the HTML parser has decoded back the way Qt Designer
    writes them in rich text
    """
    text = text.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')
    return text.replace('"', '&quot;').replace('\xa0', '&nbsp;')


class HTMLDataExtractor(HTMLParser):
    """
    Extractor for HTML strings, which only retains the stuff that's not tags.
    Many strings in the .ui files are rich text, and we only want the model
    to see (and change) the text. What is inside of <style> is not text
    """

    def __init__(self):
        HTMLParser.__init__(self)
        self.all_data = []
        self.verbatim = 0

    def handle_starttag(self, tag, attrs):
        if tag in ('style', 'script'):
            self.verbatim += 1

    def handle_endtag(self, tag):
        if tag in ('style', 'script') and self.verbatim > 0:
            self.verbatim -= 1

    def handle_data(self, data):
        string = data.strip()
        if len(string) and not self.verbatim:
            self.all_data.append(string)


class HTMLDataTranslator(HTMLParser):
    """
    Translator for HTML strings. It puts the string back together with the
    text replaced by the translations, which are taken from the list starting
    at token_index. If the translations don't match the text, success is set
    to False and the text is left as it was.

    Everything that is not text is written the way it is in the source (tags,
    with <br/> staying <br/>, the document type, comments), and in rich text
    the characters that have to be escaped (&lt; &gt; &amp; &quot; &nbsp;) are
    escaped again. Plain text is not escaped, because there an ampersand is a
    keyboard accelerator
    """

    def __init__(self, token_list, token_index, rich_text=True):
        HTMLParser.__init__(self)
        self.token_list = token_list
        self.token_index = token_index
        self.rich_text = rich_text
        self.verbatim = 0
        self.result = ''
        self.success = True

    def handle_starttag(self, tag, attrs):
        self.result += self.get_starttag_text()
        if tag in ('style', 'script'):
            self.verbatim += 1

    def handle_startendtag(self, tag, attrs):
        self.result += self.get_starttag_text()

    def handle_endtag(self, tag):
        self.result += f'</{tag}>'
        if tag in ('style', 'script') and self.verbatim > 0:
            self.verbatim -= 1

    def handle_decl(self, decl):
        self.result += f'<!{decl}>'

    def handle_comment(self, data):
        self.result += f'<!--{data}-->'

    def emit(self, data):
        self.result += escape_html_text(data) if self.rich_text else data

    def handle_data(self, data):
        if self.verbatim:
            self.result += data
            return

        string = data.strip()
        if len(string):
            if self.token_index >= len(self.token_list):
                print('  Replacement list size mismatch')
                self.success = False
                self.emit(data)
            else:
                t = self.token_list[self.token_index]
                if t.original != string:
                    print(f'  Mismatch, original "{t.original}" != "{string}"')
                    self.success = False
                    self.emit(data)
                else:
                    self.emit(data.replace(t.original, t.translated))
                self.token_index += 1
        else:
            self.emit(data)


class Translator:
    """Translates the unfinished strings in the .ts file of one locale"""

    def __init__(self, rootdir, locale):
        self.locale = locale
        self.tsfile = os.path.join(rootdir, f'GUI/Qt/Translations/itksnap_{locale}.ts')
        self.tree = ET.parse(self.tsfile)
        self.root = self.tree.getroot()

        # Collect the messages to translate, context by context
        self.all_con = []
        for context in self.root.findall('context'):
            all_tran = []
            for message in context.findall('message'):
                source = message.find('source')
                translation = message.find('translation')
                if source is None or source.text is None or translation is None:
                    continue
                if translation.attrib.get('type') != 'unfinished':
                    continue

                # Plural forms have a translation for each form, we can't do those
                if message.attrib.get('numerus') == 'yes':
                    continue

                # Links to resources are not text
                if 'qrc:/' in source.text:
                    continue

                htmlextr = HTMLDataExtractor()
                htmlextr.feed(source.text)
                all_tran.append({'message': message, 'text': source.text, 'strings': htmlextr.all_data})
            if len(all_tran) > 0:
                self.all_con.append({'context': context, 'tran': all_tran})

    def count(self):
        """Number of messages that need to be translated"""
        return sum(len(con['tran']) for con in self.all_con)

    def list(self):
        """Print what would be translated"""
        for con in self.all_con:
            print(f"  {con['context'].find('name').text}:")
            for tran in con['tran']:
                print(f"    {tran['text']!r}")

    def translate(self, client, model):
        """Translate the messages. Returns the number of messages translated"""
        n_done = 0
        for con in self.all_con:
            name = con['context'].find('name').text
            all_strings = [x for xs in con['tran'] for x in xs['strings']]
            if not len(all_strings):
                continue

            print(f'Translating {name} to {self.locale}')
            gpt = translate_strings(client, model, self.locale, all_strings)
            if gpt is None:
                print(f'  No translation was returned for {name}')
                continue

            gpt_index = 0
            for tran in con['tran']:
                translation = tran['message'].find('translation')
                htmltran = HTMLDataTranslator(gpt, gpt_index, is_rich_text(tran['text']))
                htmltran.feed(tran['text'])
                htmltran.close()
                gpt_index = htmltran.token_index
                if htmltran.success:
                    translation.text = htmltran.result
                    translation.attrib.pop('type', None)
                    n_done += 1
        return n_done

    def save(self):
        # ElementTree drops the document type, which Qt has in its .ts files
        body = ET.tostring(self.root, encoding='unicode')
        with open(self.tsfile, 'wt', encoding='utf-8') as f:
            f.write('<?xml version="1.0" encoding="utf-8"?>\n<!DOCTYPE TS>\n')
            f.write(body)
            f.write('\n')
        print(f'Wrote {self.tsfile}')


def main():
    default_root = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
    parse = argparse.ArgumentParser(description='Translate unfinished strings in the ITK-SNAP .ts files')
    parse.add_argument('--rootdir', default=default_root,
                       help='Top of the ITK-SNAP source tree (default: %(default)s)')
    parse.add_argument('--locales', nargs='+', default=DEFAULT_LOCALES,
                       help='Locales to translate (default: %(default)s)')
    parse.add_argument('--api-key-file', default=None,
                       help=f'File with the OpenAI API key, used if OPENAI_API_KEY is not set '
                            f'(default: {DEFAULT_API_KEY_FILE})')
    parse.add_argument('--model', default=DEFAULT_MODEL,
                       help='OpenAI model to use (default: %(default)s)')
    parse.add_argument('--dry-run', action='store_true',
                       help='List the strings that need translation and do nothing else')
    parse.add_argument('--show-prompt', action='store_true',
                       help='Print the instructions given to the model for each locale and exit')
    args = parse.parse_args()

    if args.show_prompt:
        for locale in args.locales:
            print(f'===== {locale} =====\n{make_instructions(locale)}')
        return 0

    translators = [Translator(args.rootdir, locale) for locale in args.locales]
    for t in translators:
        print(f'{t.locale}: {t.count()} strings to translate')
        if args.dry_run:
            t.list()

    if args.dry_run or not any(t.count() for t in translators):
        return 0

    client = make_client(args.api_key_file)
    for t in translators:
        if t.count():
            n = t.translate(client, args.model)
            print(f'{t.locale}: translated {n} of {t.count()} strings')
            t.save()
    return 0


if __name__ == '__main__':
    sys.exit(main())
