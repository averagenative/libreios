/*
 * Copyright (c) 2026 The LibreiOS project
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library. If not, see <http://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#pragma once

#include "print/gtkpagesetup.h"
#include "print/gtkprintoperation-private.h"

G_BEGIN_DECLS

/* Printing shows the dialog of iOS, which has the printers, the copies and the
 * pages. It wants to have the pages first, so GTK asks nothing before it draws. */

/* Takes TASK, which returns a boolean, or GTK_DIALOG_ERROR_DISMISSED. PDF can
 * be a picture too. */
void            gtk_ios_print               (GBytes       *pdf,
                                             const char   *name,
                                             GTask        *task);
/* What is written to it is printed when it is closed */
GOutputStream * gtk_ios_print_stream_new    (const char   *name);
/* the paper of the region that is set on the phone */
const char *    gtk_ios_get_paper_name      (void);

/* for GtkPrintOperation: draw into a PDF, and show the dialog at the end */
void            gtk_ios_print_operation_start (GtkPrintOperation *op);

G_END_DECLS
