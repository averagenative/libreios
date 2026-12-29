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

#include "config.h"

#include <cairo-pdf.h>
#include <glib/gi18n-lib.h>

#include "gtkdialogerror.h"
#include "gtkprintios-private.h"

#include "gdk/ios/gdkiosroot-private.h"

#import <UIKit/UIKit.h>

const char *
gtk_ios_get_paper_name (void)
{
  /* as CLDR has it */
  NSArray<NSString *> *letter = @[@"BZ", @"CA", @"CL", @"CO", @"CR", @"GT", @"MX", @"NI", @"PA", @"PH", @"PR", @"SV", @"US", @"VE"];
  NSString *region = NSLocale.currentLocale.countryCode;

  return region != nil && [letter containsObject:region] ? GTK_PAPER_NAME_LETTER : GTK_PAPER_NAME_A4;
}

void
gtk_ios_print (GBytes     *pdf,
               const char *name,
               GTask      *task)
{
  UIPrintInteractionController *controller = [UIPrintInteractionController sharedPrintController];
  NSData *data = [NSData dataWithBytes:g_bytes_get_data (pdf, NULL) length:g_bytes_get_size (pdf)];
  UIView *root = (__bridge UIView *) _gdk_ios_root_get_root_view ();
  UIPrintInfo *info = [UIPrintInfo printInfo];
  UIPrintInteractionCompletionHandler done;
  BOOL shown;

  if (root == nil || !UIPrintInteractionController.isPrintingAvailable ||
      ![UIPrintInteractionController canPrintData:data])
    {
      g_task_return_new_error (task, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_FAILED, "iOS cannot print this");
      g_object_unref (task);
      return;
    }

  info.outputType = UIPrintInfoOutputGeneral;
  info.jobName = name != NULL ? @(name) : NSProcessInfo.processInfo.processName;
  controller.printInfo = info;
  controller.printingItem = data;

  done = ^(UIPrintInteractionController *finished, BOOL completed, NSError *error) {
    if (completed)
      g_task_return_boolean (task, TRUE);
    else if (error != nil)
      g_task_return_new_error (task, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_FAILED, "%s", error.localizedDescription.UTF8String);
    else
      g_task_return_new_error (task, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED, "Dismissed by user");
    g_object_unref (task);
  };

  if (UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPad)
    shown = [controller presentFromRect:CGRectMake (CGRectGetMidX (root.bounds), CGRectGetMidY (root.bounds), 1, 1)
                                 inView:root
                               animated:YES
                      completionHandler:done];
  else
    shown = [controller presentAnimated:YES completionHandler:done];

  if (!shown)
    {
      g_task_return_new_error (task, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_FAILED, "iOS does not show its print dialog now");
      g_object_unref (task);
    }
}

typedef struct
{
  gboolean done;
  GError *error;
} PrintResult;

static void
print_done (GObject      *source,
            GAsyncResult *result,
            gpointer      data)
{
  PrintResult *print = data;

  g_task_propagate_boolean (G_TASK (result), &print->error);
  print->done = TRUE;
  /* UIKit calls from within the poll, which would go on */
  g_main_context_wakeup (NULL);
}

/* shows the dialog and waits for its end, as GTK does it elsewhere too */
static gboolean
print_and_wait (GBytes      *pdf,
                const char  *name,
                GError     **error)
{
  PrintResult result = { FALSE, NULL };

  gtk_ios_print (pdf, name, g_task_new (NULL, NULL, print_done, &result));
  while (!result.done)
    g_main_context_iteration (NULL, TRUE);

  if (result.error == NULL)
    return TRUE;
  g_propagate_error (error, result.error);
  return FALSE;
}

/* The stream of GtkPrintDialog */

typedef struct
{
  __unsafe_unretained dispatch_semaphore_t done;
  GError *error;
} PrintWait;

static void
wake (GObject      *source,
      GAsyncResult *result,
      gpointer      data)
{
  PrintWait *wait = data;

  g_task_propagate_boolean (G_TASK (result), &wait->error);
  dispatch_semaphore_signal (wait->done);
}

typedef struct
{
  GMemoryOutputStream parent_instance;
  char *name;
} GtkIOSPrintStream;

typedef struct { GMemoryOutputStreamClass parent_class; } GtkIOSPrintStreamClass;

static GType gtk_ios_print_stream_get_type (void);
G_DEFINE_TYPE (GtkIOSPrintStream, gtk_ios_print_stream, G_TYPE_MEMORY_OUTPUT_STREAM)

static gboolean
gtk_ios_print_stream_close (GOutputStream  *stream,
                            GCancellable   *cancellable,
                            GError        **error)
{
  GtkIOSPrintStream *self = (GtkIOSPrintStream *) stream;
  gboolean printed = TRUE;
  GError *problem = NULL;
  GBytes *pdf;

  G_OUTPUT_STREAM_CLASS (gtk_ios_print_stream_parent_class)->close_fn (stream, cancellable, NULL);
  if (g_memory_output_stream_get_data_size (G_MEMORY_OUTPUT_STREAM (stream)) == 0 ||
      g_cancellable_is_cancelled (cancellable))
    return TRUE;

  pdf = g_bytes_new (g_memory_output_stream_get_data (G_MEMORY_OUTPUT_STREAM (stream)),
                     g_memory_output_stream_get_data_size (G_MEMORY_OUTPUT_STREAM (stream)));
  /* g_output_stream_splice_async() can come here on another thread */
  if (NSThread.isMainThread)
    printed = print_and_wait (pdf, self->name, &problem);
  else
    {
      dispatch_semaphore_t done = dispatch_semaphore_create (0);
      PrintWait *wait = g_new0 (PrintWait, 1);

      wait->done = done;
      /* no loop of its own in there: blocks of the main queue would not run */
      dispatch_async (dispatch_get_main_queue (), ^{
        gtk_ios_print (pdf, self->name, g_task_new (NULL, NULL, wake, wait));
      });
      dispatch_semaphore_wait (done, DISPATCH_TIME_FOREVER);
      problem = wait->error;
      printed = problem == NULL;
      g_free (wait);
    }
  g_bytes_unref (pdf);
  if (problem != NULL)
    g_propagate_error (error, problem);

  return printed;
}

static void
gtk_ios_print_stream_close_async (GOutputStream       *stream,
                                  int                  io_priority,
                                  GCancellable        *cancellable,
                                  GAsyncReadyCallback  callback,
                                  gpointer             data)
{
  GTask *task = g_task_new (stream, cancellable, callback, data);
  GMemoryOutputStream *memory = G_MEMORY_OUTPUT_STREAM (stream);
  gsize size;
  GBytes *pdf;

  G_OUTPUT_STREAM_CLASS (gtk_ios_print_stream_parent_class)->close_fn (stream, cancellable, NULL);
  size = g_memory_output_stream_get_data_size (memory);
  if (size == 0 || g_cancellable_is_cancelled (cancellable))
    {
      g_task_return_boolean (task, TRUE);
      g_object_unref (task);
      return;
    }

  pdf = g_bytes_new (g_memory_output_stream_get_data (memory), size);
  gtk_ios_print (pdf, ((GtkIOSPrintStream *) stream)->name, task);
  g_bytes_unref (pdf);
}

static gboolean
gtk_ios_print_stream_close_finish (GOutputStream  *stream,
                                   GAsyncResult   *result,
                                   GError        **error)
{
  return g_task_propagate_boolean (G_TASK (result), error);
}

static void
gtk_ios_print_stream_finalize (GObject *object)
{
  g_free (((GtkIOSPrintStream *) object)->name);
  G_OBJECT_CLASS (gtk_ios_print_stream_parent_class)->finalize (object);
}

static void
gtk_ios_print_stream_class_init (GtkIOSPrintStreamClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = gtk_ios_print_stream_finalize;
  G_OUTPUT_STREAM_CLASS (klass)->close_fn = gtk_ios_print_stream_close;
  G_OUTPUT_STREAM_CLASS (klass)->close_async = gtk_ios_print_stream_close_async;
  G_OUTPUT_STREAM_CLASS (klass)->close_finish = gtk_ios_print_stream_close_finish;
}

static void
gtk_ios_print_stream_init (GtkIOSPrintStream *self)
{
}

GOutputStream *
gtk_ios_print_stream_new (const char *name)
{
  GtkIOSPrintStream *self = g_object_new (gtk_ios_print_stream_get_type (),
                                          "realloc-function", g_realloc,
                                          "destroy-function", g_free,
                                          NULL);

  self->name = g_strdup (name);

  return G_OUTPUT_STREAM (self);
}

/* GtkPrintOperation: draws a PDF in memory */

typedef struct
{
  cairo_surface_t *surface;
  GByteArray *pdf;
} PrintData;

static void
print_data_free (gpointer data)
{
  PrintData *print = data;

  cairo_surface_destroy (print->surface);
  g_byte_array_unref (print->pdf);
  g_free (print);
}

static cairo_status_t
write_pdf (void                *pdf,
           const unsigned char *data,
           unsigned int         length)
{
  g_byte_array_append (pdf, data, length);

  return CAIRO_STATUS_SUCCESS;
}

static void
start_page (GtkPrintOperation *op,
            GtkPrintContext   *context,
            GtkPageSetup      *setup)
{
  PrintData *print = op->priv->platform_data;

  cairo_pdf_surface_set_size (print->surface,
                              gtk_page_setup_get_paper_width (setup, GTK_UNIT_POINTS),
                              gtk_page_setup_get_paper_height (setup, GTK_UNIT_POINTS));
}

static void
end_page (GtkPrintOperation *op,
          GtkPrintContext   *context)
{
  cairo_show_page (gtk_print_context_get_cairo_context (context));
}

static void
set_result (GtkPrintOperation *op,
            GError            *error)
{
  gboolean dismissed = g_error_matches (error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED);

  if (dismissed)
    op->priv->cancelled = TRUE;
  else if (error != NULL && op->priv->error == NULL)
    op->priv->error = g_error_new_literal (GTK_PRINT_ERROR, GTK_PRINT_ERROR_GENERAL, error->message);
  g_clear_error (&error);
  _gtk_print_operation_set_status (op,
                                   dismissed || op->priv->error != NULL ? GTK_PRINT_STATUS_FINISHED_ABORTED
                                                                        : GTK_PRINT_STATUS_FINISHED,
                                   NULL);
}

static void
operation_done (GObject      *op,
                GAsyncResult *result,
                gpointer      data)
{
  GError *error = NULL;

  g_task_propagate_boolean (G_TASK (result), &error);
  set_result (GTK_PRINT_OPERATION (op), error);
}

static void
end_run (GtkPrintOperation *op,
         gboolean           wait,
         gboolean           cancelled)
{
  PrintData *print = op->priv->platform_data;
  GBytes *pdf;

  cairo_surface_finish (print->surface);
  if (cancelled)
    return;

  pdf = g_bytes_new (print->pdf->data, print->pdf->len);
  _gtk_print_operation_set_status (op, GTK_PRINT_STATUS_SENDING_DATA, NULL);
  if (wait)
    {
      GError *error = NULL;

      print_and_wait (pdf, op->priv->job_name, &error);
      set_result (op, error);
    }
  else
    gtk_ios_print (pdf, op->priv->job_name, g_task_new (op, NULL, operation_done, NULL));
  g_bytes_unref (pdf);
}

void
gtk_ios_print_operation_start (GtkPrintOperation *op)
{
  GtkPrintOperationPrivate *priv = op->priv;
  GtkPageSetup *setup = priv->default_page_setup != NULL ? g_object_ref (priv->default_page_setup) : gtk_page_setup_new ();
  PrintData *print = g_new0 (PrintData, 1);
  cairo_t *cr;

  print->pdf = g_byte_array_new ();
  print->surface = cairo_pdf_surface_create_for_stream (write_pdf, print->pdf,
                                                        gtk_page_setup_get_paper_width (setup, GTK_UNIT_POINTS),
                                                        gtk_page_setup_get_paper_height (setup, GTK_UNIT_POINTS));
  cairo_surface_set_fallback_resolution (print->surface, 300, 300);

  priv->print_context = _gtk_print_context_new (op);
  _gtk_print_context_set_hard_margins (priv->print_context, 0, 0, 0, 0);
  _gtk_print_context_set_page_setup (priv->print_context, setup);
  cr = cairo_create (print->surface);
  gtk_print_context_set_cairo_context (priv->print_context, cr, 72, 72);
  cairo_destroy (cr);
  g_object_unref (setup);

  priv->platform_data = print;
  priv->free_platform_data = print_data_free;
  priv->start_page = start_page;
  priv->end_page = end_page;
  priv->end_run = end_run;

  /* all of them, once: the dialog asks for the pages and the copies */
  priv->print_pages = GTK_PRINT_PAGES_ALL;
  priv->manual_num_copies = 1;
  priv->manual_number_up = 1;
  priv->manual_scale = 1;
  priv->manual_page_set = GTK_PAGE_SET_ALL;
}
