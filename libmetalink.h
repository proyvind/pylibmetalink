#ifndef PYLIBMETALINK_H
#define PYLIBMETALINK_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <structmember.h>
#include <metalink/metalink_parser.h>

/* The parser result is released once the Python snapshot is complete. */
typedef struct {
    PyObject_HEAD
    PyObject *files;
    PyObject *identity;
    PyObject *tags;
} cMetalinkObject;

#endif
