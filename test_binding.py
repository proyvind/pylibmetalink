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

    def test_shared_document(self):
        from concurrent.futures import ThreadPoolExecutor
        import threading

        doc = cMetalink.metalink(XML)
        start = threading.Barrier(4, timeout=30)

        def exercise(worker):
            start.wait()
            for i in range(250):
                if worker in (0, 3):
                    doc.__init__(XML)
                elif worker == 1:
                    doc.tags = str(i)
                    doc.identity = str(i)
                else:
                    self.assertEqual(doc.files[0]['size'], 42)
                    for value in (doc.tags, doc.identity):
                        self.assertTrue(value is None or isinstance(value, str))

        with ThreadPoolExecutor(max_workers=4) as pool:
            list(pool.map(exercise, range(4)))

    def test_free_threaded_import(self):
        import sys
        import sysconfig

        if sysconfig.get_config_var('Py_GIL_DISABLED') and 'gil' not in sys._xoptions:
            self.assertFalse(sys._is_gil_enabled())
