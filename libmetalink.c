#include "libmetalink.h"

static const char __author__[] =
"The libmetalink python module was written by:\n\
\n\
Per Øyvind Karlsen <peroyvind@mandriva.org>\n";

#include <limits.h>

#ifdef Py_GIL_DISABLED
#define LOCK_DOC(obj) Py_BEGIN_CRITICAL_SECTION(obj)
#define UNLOCK_DOC() Py_END_CRITICAL_SECTION()
#else
#define LOCK_DOC(obj) do {
#define UNLOCK_DOC() } while (0)
#endif

/* Both helpers consume the new reference, including on failure. */
static int put(PyObject *dict, const char *key, PyObject *value)
{
    if (!value)
        return -1;
    int rc = PyDict_SetItemString(dict, key, value);
    Py_DECREF(value);
    return rc;
}

static int append(PyObject *list, PyObject *item)
{
    if (!item)
        return -1;
    int rc = PyList_Append(list, item);
    Py_DECREF(item);
    return rc;
}

static PyObject *checksums(metalink_checksum_t **p)
{
    PyObject *dict = PyDict_New();
    if (!dict)
        return NULL;
    for (; *p; ++p) {
        if ((*p)->type && put(dict, (*p)->type, Py_BuildValue("s", (*p)->hash)) < 0) {
            Py_DECREF(dict);
            return NULL;
        }
    }
    return dict;
}

static PyObject *chunks(metalink_chunk_checksum_t *chunk)
{
    PyObject *pieces = PyList_New(0);
    if (!pieces)
        return NULL;
    for (metalink_piece_hash_t **p = chunk->piece_hashes; p && *p; ++p) {
        if (append(pieces, Py_BuildValue("(is)", (*p)->piece, (*p)->hash)) < 0) {
            Py_DECREF(pieces);
            return NULL;
        }
    }
    PyObject *dict = Py_BuildValue("{s:i,s:s,s:O}", "size", chunk->length,
                                   "type", chunk->type, "piece_hashes", pieces);
    Py_DECREF(pieces);
    return dict;
}

static PyObject *resources(metalink_resource_t **p)
{
    PyObject *list = PyList_New(0);
    if (!list)
        return NULL;
    for (; *p; ++p) {
        metalink_resource_t *r = *p;
        PyObject *dict = Py_BuildValue("{ss}", "type", r->type);
        if (!dict ||
            (r->location && put(dict, "location", PyUnicode_FromString(r->location)) < 0) ||
            (r->preference && put(dict, "preference", PyLong_FromLong(r->preference)) < 0) ||
            (r->url && put(dict, "url", PyUnicode_FromString(r->url)) < 0)) {
            Py_XDECREF(dict);
            Py_DECREF(list);
            return NULL;
        }
        if (append(list, dict) < 0) {
            Py_DECREF(list);
            return NULL;
        }
    }
    return list;
}

static PyObject *file_info(metalink_file_t *f)
{
    PyObject *dict = Py_BuildValue("{s:s,s:L,s:s}", "filename", f->name,
                                   "size", f->size, "os", f->os);
    if (!dict ||
        (f->checksums && put(dict, "checksums", checksums(f->checksums)) < 0) ||
        (f->chunk_checksum && put(dict, "chunk_checksum", chunks(f->chunk_checksum)) < 0) ||
        (f->resources && put(dict, "resources", resources(f->resources)) < 0)) {
        Py_XDECREF(dict);
        return NULL;
    }
    return dict;
}

static metalink_t *parse(PyObject *arg, PyObject *error)
{
    PyObject *data;
    if (PyUnicode_Check(arg) || PyObject_CheckBuffer(arg))
        data = Py_NewRef(arg);
    else {
        PyObject *read = PyObject_GetAttrString(arg, "read");
        if (!read) {
            if (PyErr_ExceptionMatches(PyExc_AttributeError))
                PyErr_SetString(PyExc_TypeError, "expected XML text, a buffer or a file");
            return NULL;
        }
        data = PyObject_CallNoArgs(read);
        Py_DECREF(read);
    }
    if (!data)
        return NULL;
    if (PyUnicode_Check(data)) {
        PyObject *bytes = PyUnicode_AsUTF8String(data);
        Py_DECREF(data);
        if (!bytes)
            return NULL;
        data = bytes;
    }
    Py_buffer view;
    int rc = PyObject_GetBuffer(data, &view, PyBUF_SIMPLE);
    Py_DECREF(data);
    if (rc < 0)
        return NULL;
    metalink_t *doc = NULL;
    /* Both XML backends narrow the length to int. */
    if (view.len > INT_MAX)
        PyErr_SetString(PyExc_OverflowError, "XML input exceeds INT_MAX bytes");
    else if (view.len <= 0)
        PyErr_SetString(error, "Empty XML document");
    else {
        metalink_error_t status = metalink_parse_memory(view.buf, (size_t)view.len, &doc);
        if (status || !doc) {
            metalink_delete(doc);
            doc = NULL;
            PyErr_Format(error, "libmetalink parse error %d", (int)status);
        }
    }
    PyBuffer_Release(&view);
    return doc;
}

static int init(cMetalinkObject *self, PyObject *args, PyObject *kwargs)
{
    static char *names[] = {"arg", NULL};
    PyObject *arg = NULL;
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "|O:metalink", names, &arg))
        return -1;

    metalink_t *doc = NULL;
    if (arg) {
        PyObject *error = PyObject_GetAttrString((PyObject *)Py_TYPE(self), "_error");
        if (!error)
            return -1;
        if (!PyExceptionClass_Check(error)) {
            Py_DECREF(error);
            PyErr_SetString(PyExc_TypeError, "invalid Metalink exception class");
            return -1;
        }
        doc = parse(arg, error);
        Py_DECREF(error);
        if (!doc)
            return -1;
    }

    PyObject *files = PyList_New(0), *identity = NULL, *tags = NULL;
    if (!files)
        goto fail;
    for (metalink_file_t **p = doc ? doc->files : NULL; p && *p; ++p)
        if (append(files, file_info(*p)) < 0)
            goto fail;
    identity = Py_BuildValue("s", doc ? doc->identity : NULL);
    if (!identity)
        goto fail;
    tags = Py_BuildValue("s", doc ? doc->tags : NULL);
    if (!tags)
        goto fail;
    metalink_delete(doc);

    /* Commit only after successful parsing, including repeated __init__. */
    PyObject *old_files, *old_identity, *old_tags;
    LOCK_DOC(self);
    old_files = self->files;
    old_identity = self->identity;
    old_tags = self->tags;
    self->files = files;
    self->identity = identity;
    self->tags = tags;
    UNLOCK_DOC();
    Py_XDECREF(old_files);
    Py_XDECREF(old_identity);
    Py_XDECREF(old_tags);
    return 0;
fail:
    metalink_delete(doc);
    Py_XDECREF(identity);
    Py_XDECREF(files);
    return -1;
}

static int traverse(cMetalinkObject *self, visitproc visit, void *arg)
{
    Py_VISIT(Py_TYPE(self));
    Py_VISIT(self->files);
    Py_VISIT(self->identity);
    Py_VISIT(self->tags);
    return 0;
}

static int clear(cMetalinkObject *self)
{
    Py_CLEAR(self->files);
    Py_CLEAR(self->identity);
    Py_CLEAR(self->tags);
    return 0;
}

static void dealloc(cMetalinkObject *self)
{
    PyTypeObject *type = Py_TYPE(self);
    PyObject_GC_UnTrack(self);
    clear(self);
    type->tp_free((PyObject *)self);
    Py_DECREF(type);
}

static PyObject **field(cMetalinkObject *self, void *tags)
{
    return tags ? &self->tags : &self->identity;
}

static PyObject *get_text(cMetalinkObject *self, void *tags)
{
    PyObject *result;
    LOCK_DOC(self);
    result = Py_XNewRef(*field(self, tags));
    UNLOCK_DOC();
    return result ? result : Py_NewRef(Py_None);
}

static PyObject *get_files(cMetalinkObject *self, void *closure)
{
    (void)closure;
    PyObject *result;
    LOCK_DOC(self);
    result = Py_XNewRef(self->files);
    UNLOCK_DOC();
    if (!result)
        PyErr_SetString(PyExc_AttributeError, "files");
    return result;
}

static int set_text(cMetalinkObject *self, PyObject *value, void *tags)
{
    if (!value || !PyUnicode_Check(value)) {
        PyErr_SetString(PyExc_TypeError, "expected str");
        return -1;
    }
    PyObject **slot = field(self, tags);
    PyObject *old;
    LOCK_DOC(self);
    old = *slot;
    *slot = Py_NewRef(value);
    UNLOCK_DOC();
    /* A finalizer may re-enter Python. */
    Py_XDECREF(old);
    return 0;
}

static char tags_marker;
static PyGetSetDef attributes[] = {
    {"identity", (getter)get_text, (setter)set_text, "Metalink identity", NULL},
    {"tags", (getter)get_text, (setter)set_text, "Metalink tags", &tags_marker},
    {"files", (getter)get_files, NULL, "List of files", NULL},
    {NULL}
};

static PyType_Slot slots[] = {
    {Py_tp_doc, "metalink([arg]) accepts XML text, a buffer or a readable file. Keep buffer contents stable during parsing."},
    {Py_tp_new, PyType_GenericNew},
    {Py_tp_init, init},
    {Py_tp_dealloc, dealloc},
    {Py_tp_traverse, traverse},
    {Py_tp_clear, clear},
    {Py_tp_getset, attributes},
    {0, NULL}
};

static PyType_Spec spec = {
    .name = "cMetalink.metalink",
    .basicsize = sizeof(cMetalinkObject),
    .flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    .slots = slots
};

static int module_exec(PyObject *module)
{
    PyObject *error = PyErr_NewException("cMetalink.Error", NULL, NULL);
    if (!error)
        return -1;
    PyObject *type = PyType_FromSpec(&spec);
    int rc = -1;
    if (type && PyObject_SetAttrString(type, "_error", error) == 0 &&
        PyModule_AddObjectRef(module, "Error", error) == 0 &&
        PyModule_AddObjectRef(module, "metalink", type) == 0 &&
        PyModule_AddStringConstant(module, "__author__", __author__) == 0 &&
        PyModule_AddStringConstant(module, "__version__", VERSION) == 0)
        rc = 0;
    Py_XDECREF(type);
    Py_DECREF(error);
    return rc;
}

static PyModuleDef_Slot module_slots[] = {
    {Py_mod_exec, module_exec},
#ifdef Py_GIL_DISABLED
    {Py_mod_gil, Py_MOD_GIL_NOT_USED},
#endif
    {0, NULL}
};
static struct PyModuleDef module = {
    PyModuleDef_HEAD_INIT,
    .m_name = "cMetalink",
    .m_doc = "Python bindings for libmetalink.",
    .m_size = 0,
    .m_slots = module_slots
};

PyMODINIT_FUNC PyInit_cMetalink(void)
{
    return PyModuleDef_Init(&module);
}
