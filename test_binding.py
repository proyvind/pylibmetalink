"""Integration tests against the installed cMetalink extension."""
import io
import unittest

import cMetalink

XML = ('<metalink xmlns="urn:ietf:params:xml:ns:metalink">'
       '<file name="ø.txt"><size>42</size>'
       '<url>https://example.org/file</url></file></metalink>')


class BindingTest(unittest.TestCase):
    def test_inputs(self):
        data = XML.encode()
        for source in (XML, data, memoryview(data), io.BytesIO(data), io.StringIO(XML)):
            with self.subTest(source=type(source)):
                item, = cMetalink.metalink(source).files
                self.assertEqual(item['filename'], 'ø.txt')
                self.assertEqual(item['size'], 42)
                self.assertEqual(item['resources'][0]['url'], 'https://example.org/file')

    def test_failed_reinit(self):
        doc = cMetalink.metalink(XML)
        with self.assertRaises(cMetalink.Error):
            doc.__init__(XML[:-1])
        self.assertEqual(doc.files[0]['filename'], 'ø.txt')

    def test_metadata(self):
        doc = cMetalink.metalink()
        doc.tags = 'test'
        doc.identity = 'ø'
        self.assertEqual((doc.tags, doc.identity), ('test', 'ø'))

    def test_invalid_type(self):
        with self.assertRaises(TypeError):
            cMetalink.metalink(42)
