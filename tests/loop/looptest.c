/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* looptest.c - does GLib's main loop work when UIKit has the same thread?
 *
 * An ordinary GLib program: main() blocks in g_main_loop_run(). LOOPTEST in
 * the environment says what to do:
 *
 *   basic    timers, idles, sockets, threads, nested loops, UIKit callbacks
 *   screens  a sheet and a rotation, with a timer that must not stop
 *   watch    log each gap of a 10 ms timer, until the app ends: scroll by
 *            hand or with XCUITest, or send the app to the background
 *   idle     nothing for LOOPTEST_SECONDS (60), and the CPU that it took
 *   plain    only show the list and return: UIKit alone, to compare. The
 *            shell ends the app then, unless it is changed not to
 *   quit     return 3 from main()
 *
 * LOOPTEST_LOG names a file that gets the lines too.
 */

#include "ui.h"

#include <errno.h>
#include <glib-unix.h>
#include <glib/gstdio.h>
#include <mach/mach.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>

static GMainLoop *main_loop;
static gint64 started;
static gint failures;

static void
write_log(const gchar *line)
{
	const gchar *path = g_getenv("LOOPTEST_LOG");
	FILE *file = path != NULL ? fopen(path, "a") : NULL;
	double time = (g_get_monotonic_time() - started) / 1e6;

	fprintf(stderr, "looptest %8.3f %s\n", time, line);
	if (file != NULL) {
		fprintf(file, "%8.3f %s\n", time, line);
		fclose(file);
	}
}

static void
say(
	const gchar	*format,
	...
) G_GNUC_PRINTF(1, 2);

static void
say(
	const gchar	*format,
	...
)
{
	va_list args;
	gchar *line;

	va_start(args, format);
	line = g_strdup_vprintf(format, args);
	va_end(args);
	write_log(line);
	g_free(line);
}

static void
result(
	gboolean	 ok,
	const gchar	*name,
	const gchar	*detail
)
{
	if (!ok)
		failures++;
	say("%s %s: %s", ok ? "ok" : "FAILED", name, detail);
}

static gboolean
quit_loop(gpointer data)
{
	g_main_loop_quit(data);
	return G_SOURCE_REMOVE;
}

/* Run @loop until it quits, or for @seconds. FALSE: the time was up. */
typedef struct {
	GMainLoop *loop;
	gboolean late;
} Limit;

static gboolean
too_late(gpointer data)
{
	Limit *limit = data;

	limit->late = TRUE;
	g_main_loop_quit(limit->loop);
	return G_SOURCE_CONTINUE;
}

static gboolean
run_loop(
	GMainLoop	*loop,
	guint		 seconds
)
{
	Limit limit = { NULL, FALSE };
	guint id;

	limit.loop = loop;
	id = g_timeout_add_seconds(seconds, too_late, &limit);
	g_main_loop_run(loop);
	g_source_remove(id);
	return !limit.late;
}

static void
finished(gpointer data)
{
	g_main_loop_quit(data);
}

/* --- delays --- */

static gint
compare_delays(
	gconstpointer	a,
	gconstpointer	b
)
{
	gint64 x = *(const gint64 *)a;
	gint64 y = *(const gint64 *)b;

	return x < y ? -1 : x > y;
}

static gchar *
describe(GArray *delays)
{
	g_array_sort(delays, compare_delays);
	if (delays->len == 0)
		return g_strdup("none");
#define AT(share) (g_array_index(delays, gint64, (guint)((delays->len - 1) * (share))) / 1000.0)
	return g_strdup_printf("%u, median %.3f ms, 95%% %.3f ms, longest %.3f ms", delays->len, AT(0.5), AT(0.95), AT(1));
#undef AT
}

static gint64
longest(GArray *delays)
{
	return delays->len > 0 ? g_array_index(delays, gint64, delays->len - 1) : G_MAXINT64;
}

/* --- sockets --- */

typedef struct {
	GMainLoop *loop;
	int fds[2];
	guint n;
	GArray *delays;
} Socket;

static gpointer
send_times(gpointer data)
{
	Socket *test = data;
	guint i;

	for (i = 0; i < test->n; i++) {
		gint64 now;

		/* long enough for the loop to be asleep again */
		g_usleep(g_random_int_range(3000, 30000));
		now = g_get_monotonic_time();
		if (write(test->fds[1], &now, sizeof now) != sizeof now)
			break;
	}
	return NULL;
}

static gboolean
time_arrived(
	gint		fd,
	GIOCondition	condition,
	gpointer	data
)
{
	Socket *test = data;
	gint64 sent;
	gint64 delay;

	(void)condition;
	if (read(fd, &sent, sizeof sent) != sizeof sent)
		return G_SOURCE_REMOVE;
	delay = g_get_monotonic_time() - sent;
	g_array_append_val(test->delays, delay);
	if (test->delays->len == test->n)
		g_main_loop_quit(test->loop);
	return G_SOURCE_CONTINUE;
}

/* @context: NULL, or one of a thread that GLib runs alone, to compare */
static void
test_socket(
	GMainContext	*context,
	const gchar	*name
)
{
	Socket test;
	GSource *source;
	GThread *thread;
	gchar *text;

	test.loop = g_main_loop_new(context, FALSE);
	test.n = 300;
	test.delays = g_array_new(FALSE, FALSE, sizeof(gint64));
	socketpair(AF_UNIX, SOCK_STREAM, 0, test.fds);
	source = g_unix_fd_source_new(test.fds[0], G_IO_IN);
	g_source_set_callback(source, G_SOURCE_FUNC(time_arrived), &test, NULL);
	g_source_attach(source, context);
	thread = g_thread_new("sender", send_times, &test);
	if (context == NULL)
		run_loop(test.loop, 30);
	else
		g_main_loop_run(test.loop);
	g_source_destroy(source);
	g_source_unref(source);
	close(test.fds[0]);
	g_thread_join(thread);
	close(test.fds[1]);
	text = describe(test.delays);
	result(test.delays->len == test.n, name, text);
	g_free(text);
	g_array_unref(test.delays);
	g_main_loop_unref(test.loop);
}

static gpointer
socket_alone(gpointer data)
{
	GMainContext *context = g_main_context_new();

	(void)data;
	test_socket(context, "socket, GLib alone on a thread");
	g_main_context_unref(context);
	return NULL;
}

/* --- timers and idles --- */

typedef struct {
	GMainLoop *loop;
	GArray *delays;
	gint64 due;
	guint left;
} Timers;

static gboolean
timer_fired(gpointer data)
{
	Timers *test = data;
	gint64 delay = g_get_monotonic_time() - test->due;
	guint wait = g_random_int_range(1, 40);

	g_array_append_val(test->delays, delay);
	if (--test->left == 0) {
		g_main_loop_quit(test->loop);
		return G_SOURCE_REMOVE;
	}
	test->due = g_get_monotonic_time() + wait * 1000;
	g_timeout_add(wait, timer_fired, test);
	return G_SOURCE_REMOVE;
}

static void
test_timers(void)
{
	Timers test;
	gchar *text;
	gboolean ok;

	test.loop = g_main_loop_new(NULL, FALSE);
	test.delays = g_array_new(FALSE, FALSE, sizeof(gint64));
	test.left = 200;
	test.due = g_get_monotonic_time() + 1000;
	g_timeout_add(1, timer_fired, &test);
	ok = run_loop(test.loop, 30);
	text = describe(test.delays);
	result(ok && test.left == 0 && g_array_index(test.delays, gint64, 0) >= 0, "timers", text);
	g_free(text);
	g_array_unref(test.delays);
	g_main_loop_unref(test.loop);
}

typedef struct {
	GMainLoop *loop;
	guint left;
} Count;

static gboolean
count_down(gpointer data)
{
	Count *count = data;

	if (--count->left > 0)
		return G_SOURCE_CONTINUE;
	g_main_loop_quit(count->loop);
	return G_SOURCE_REMOVE;
}

static void
test_idle_source(void)
{
	Count count;
	gint64 start = g_get_monotonic_time();
	gchar *text;
	gboolean ok;

	count.loop = g_main_loop_new(NULL, FALSE);
	count.left = 20000;
	g_idle_add(count_down, &count);
	ok = run_loop(count.loop, 30);
	text = g_strdup_printf("%.1f us for each turn of a busy loop", (g_get_monotonic_time() - start) / 20000.0);
	result(ok, "g_idle", text);
	g_free(text);
	g_main_loop_unref(count.loop);
}

/* --- threads --- */

static gboolean
invoked(gpointer data)
{
	Count *count = data;

	if (--count->left == 0)
		g_main_loop_quit(count->loop);
	return G_SOURCE_REMOVE;
}

static gpointer
invoke_often(gpointer data)
{
	guint i;

	for (i = 0; i < 5000; i++) {
		g_main_context_invoke(NULL, invoked, data);
		if (i % 10 == 0)
			g_usleep(g_random_int_range(0, 4000));
	}
	return NULL;
}

static void
test_threads(void)
{
	GThread *threads[4];
	Count count;
	gchar *text;
	gboolean ok;
	guint i;

	count.loop = g_main_loop_new(NULL, FALSE);
	count.left = 20000;
	for (i = 0; i < G_N_ELEMENTS(threads); i++)
		threads[i] = g_thread_new("invoker", invoke_often, &count);
	/* the time counts: a lost wake-up shows only as a loop that sleeps on */
	ok = run_loop(count.loop, 5);
	for (i = 0; i < G_N_ELEMENTS(threads); i++)
		g_thread_join(threads[i]);
	text = g_strdup_printf("%u of 20000 calls of g_main_context_invoke() missing%s", count.left,
		ok ? "" : ", and the loop slept");
	result(ok && count.left == 0, "threads", text);
	g_free(text);
	g_main_loop_unref(count.loop);
}

/* --- nested loops --- */

static gboolean
nest(gpointer data)
{
	guint *depth = data;
	GMainLoop *loop;

	if (++*depth == 4)
		return G_SOURCE_REMOVE;
	loop = g_main_loop_new(NULL, FALSE);
	g_timeout_add(10, nest, depth);
	g_timeout_add(100, quit_loop, loop);
	g_main_loop_run(loop);
	g_main_loop_unref(loop);
	return G_SOURCE_REMOVE;
}

static gboolean
nest_and_quit(gpointer data)
{
	Count *count = data;

	nest(&count->left);
	g_main_loop_quit(count->loop);
	return G_SOURCE_REMOVE;
}

static void
test_nested(void)
{
	Count count;
	gboolean ok;

	count.loop = g_main_loop_new(NULL, FALSE);
	count.left = 0;
	g_timeout_add(10, nest_and_quit, &count);
	ok = run_loop(count.loop, 10);
	result(ok && count.left == 4, "nested GMainLoop", "three deep");
	g_main_loop_unref(count.loop);
}

/* --- descriptors --- */

static gboolean
drain(
	gint		fd,
	GIOCondition	condition,
	gpointer	data
)
{
	char c;

	(void)condition;
	if (read(fd, &c, 1) == 1)
		invoked(data);
	return G_SOURCE_REMOVE;
}

static gpointer
write_late(gpointer data)
{
	int *fds = data;

	g_usleep(50000);
	for (; *fds >= 0; fds++)
		if (write(*fds, "x", 1) != 1)
			say("cannot write: %s", g_strerror(errno));
	return NULL;
}

/* Close a watched descriptor and get its number again for another socket. */
static void
test_reused(void)
{
	Count count;
	int old[2];
	int fresh[2];
	int ends[2] = { -1, -1 };
	guint i;
	gboolean ok = TRUE;
	GThread *thread;

	count.loop = g_main_loop_new(NULL, FALSE);
	for (i = 0; i < 20 && ok; i++) {
		guint id;

		socketpair(AF_UNIX, SOCK_STREAM, 0, old);
		id = g_unix_fd_add(old[0], G_IO_IN, drain, &count);
		g_timeout_add(5, quit_loop, count.loop);
		g_main_loop_run(count.loop);
		g_source_remove(id);
		close(old[0]);
		close(old[1]);
		socketpair(AF_UNIX, SOCK_STREAM, 0, fresh);
		count.left = 1;
		g_unix_fd_add(fresh[0], G_IO_IN, drain, &count);
		ends[0] = fresh[1];
		thread = g_thread_new("writer", write_late, ends);
		ok = run_loop(count.loop, 2) && fresh[0] == old[0];
		g_thread_join(thread);
		close(fresh[0]);
		close(fresh[1]);
	}
	result(ok, "closed descriptor, number used again", ok ? "20 times" : "the new one was not seen");
	g_main_loop_unref(count.loop);
}

static void
test_many(void)
{
	Count count;
	int ends[101];
	int fds[100][2];
	guint i;
	gboolean ok;
	GThread *thread;

	count.loop = g_main_loop_new(NULL, FALSE);
	count.left = 100;
	for (i = 0; i < 100; i++) {
		socketpair(AF_UNIX, SOCK_STREAM, 0, fds[i]);
		g_unix_fd_add(fds[i][0], G_IO_IN, drain, &count);
		ends[i] = fds[i][1];
	}
	ends[100] = -1;
	thread = g_thread_new("writer", write_late, ends);
	ok = run_loop(count.loop, 5);
	g_thread_join(thread);
	for (i = 0; i < 100; i++) {
		close(fds[i][0]);
		close(fds[i][1]);
	}
	result(ok, "100 sockets", ok ? "all seen" : "some not seen");
	g_main_loop_unref(count.loop);
}

static gboolean
hung_up(
	gint		fd,
	GIOCondition	condition,
	gpointer	data
)
{
	(void)fd;
	(void)condition;
	g_main_loop_quit(data);
	return G_SOURCE_REMOVE;
}

static void
test_hang_up(void)
{
	GMainLoop *loop = g_main_loop_new(NULL, FALSE);
	int fds[2];
	guint id;
	gboolean ok;

	socketpair(AF_UNIX, SOCK_STREAM, 0, fds);
	id = g_unix_fd_add(fds[0], G_IO_IN | G_IO_HUP, hung_up, loop);
	g_timeout_add(20, (GSourceFunc)(void *)quit_loop, loop);
	g_main_loop_run(loop);
	close(fds[1]);
	ok = run_loop(loop, 2);
	if (!ok)
		g_source_remove(id);
	close(fds[0]);
	result(ok, "other end closed", ok ? "seen" : "not seen");
	g_main_loop_unref(loop);
}

/* --- what UIKit calls while GLib waits --- */

typedef struct {
	GMainLoop *loop;
	gint64 added;
	GArray *delays;
	int fds[2];
	guint how;
} Added;

static gboolean
added_ran(gpointer data)
{
	Added *test = data;
	gint64 delay = g_get_monotonic_time() - test->added;

	g_array_append_val(test->delays, delay);
	g_main_loop_quit(test->loop);
	return G_SOURCE_REMOVE;
}

static gboolean
added_readable(
	gint		fd,
	GIOCondition	condition,
	gpointer	data
)
{
	char c;

	(void)condition;
	if (read(fd, &c, 1) != 1)
		return G_SOURCE_CONTINUE;
	return added_ran(data);
}

/* GLib does not wake up for a source that its own thread adds. */
static void
add_from_uikit(gpointer data)
{
	Added *test = data;

	test->added = g_get_monotonic_time();
	if (test->how == 0) {
		g_idle_add(added_ran, test);
	} else if (test->how == 1) {
		test->added += 20000;
		g_timeout_add(20, added_ran, test);
	} else {
		if (write(test->fds[1], "x", 1) != 1)
			return;
		g_unix_fd_add(test->fds[0], G_IO_IN, added_readable, test);
	}
}

static void
test_added(UiFrom from)
{
	static const gchar *const hows[] = { "g_idle_add", "g_timeout_add", "g_unix_fd_add" };
	Added test;
	guint i;

	test.loop = g_main_loop_new(NULL, FALSE);
	socketpair(AF_UNIX, SOCK_STREAM, 0, test.fds);
	for (test.how = 0; test.how < G_N_ELEMENTS(hows); test.how++) {
		gchar *name = g_strdup_printf("%s from a UIKit %s", hows[test.how], ui_from_name(from));
		gchar *text;
		gboolean ok = TRUE;

		test.delays = g_array_new(FALSE, FALSE, sizeof(gint64));
		for (i = 0; i < 20 && ok; i++) {
			ui_call(from, 20, add_from_uikit, &test);
			ok = run_loop(test.loop, 3);
		}
		text = describe(test.delays);
		result(ok && longest(test.delays) < 100000, name, text);
		g_free(text);
		g_free(name);
		g_array_unref(test.delays);
	}
	close(test.fds[0]);
	close(test.fds[1]);
	g_main_loop_unref(test.loop);
}

/* A UIKit callback that runs GLib itself, with more descriptors than the
 * call that waits knows of. */
static void
glib_in_uikit(gpointer data)
{
	Count *count = data;
	GMainLoop *loop = g_main_loop_new(NULL, FALSE);
	int fds[200][2];
	guint ids[200];
	guint i;

	for (i = 0; i < 200; i++) {
		socketpair(AF_UNIX, SOCK_STREAM, 0, fds[i]);
		ids[i] = g_unix_fd_add(fds[i][0], G_IO_IN, drain, count);
	}
	g_timeout_add(50, quit_loop, loop);
	g_main_loop_run(loop);
	for (i = 0; i < 200; i++) {
		g_source_remove(ids[i]);
		close(fds[i][0]);
		close(fds[i][1]);
	}
	g_main_loop_unref(loop);
	invoked(count);
}

static void
test_glib_in_uikit(void)
{
	Count count;
	guint i;
	gboolean ok = TRUE;

	count.loop = g_main_loop_new(NULL, FALSE);
	for (i = 0; i < 20 && ok; i++) {
		count.left = 1;
		ui_call(i % 2 == 0 ? UI_FROM_TIMER : UI_FROM_BLOCK, 10, glib_in_uikit, &count);
		ok = run_loop(count.loop, 5);
	}
	result(ok, "GMainLoop inside of a UIKit callback", ok ? "20 times" : "stuck");
	g_main_loop_unref(count.loop);
}

static gboolean
tick(gpointer data)
{
	guint *ticks = data;

	(*ticks)++;
	return G_SOURCE_CONTINUE;
}

typedef struct {
	GMainLoop *loop;
	guint ticks;
	guint before;
	guint after;
} Foreign;

static void
run_loop_in_uikit(gpointer data)
{
	Foreign *test = data;

	test->before = test->ticks;
	ui_run_loop(500);
	test->after = test->ticks;
	g_main_loop_quit(test->loop);
}

/* UIKit runs the run loop inside of a callback. */
static void
test_foreign(void)
{
	Foreign test;
	gint64 start = g_get_monotonic_time();
	gchar *text;
	gboolean ok;
	guint id;

	memset(&test, 0, sizeof test);
	test.loop = g_main_loop_new(NULL, FALSE);
	id = g_timeout_add(10, tick, &test.ticks);
	ui_call(UI_FROM_TIMER, 20, run_loop_in_uikit, &test);
	ok = run_loop(test.loop, 5);
	g_source_remove(id);
	text = g_strdup_printf("%u ticks of a 10 ms timer in 500 ms, back after %.0f ms",
		test.after - test.before, (g_get_monotonic_time() - start) / 1000.0);
	result(ok, "CFRunLoop inside of a UIKit callback", text);
	g_free(text);
	g_main_loop_unref(test.loop);
}

/* A timer of the default mode must go on after a stop that is not UIKit's. */
static void
test_stray_stop(void)
{
	GMainLoop *loop = g_main_loop_new(NULL, FALSE);
	gint64 start;
	gchar *text;
	gboolean ok;

	ui_call(UI_FROM_BLOCK, 20, ui_stop_run_loop, NULL);
	g_timeout_add(100, quit_loop, loop);
	g_main_loop_run(loop);
	start = g_get_monotonic_time();
	ui_call(UI_FROM_TIMER, 10, finished, loop);
	ok = run_loop(loop, 5);
	text = g_strdup_printf("a default timer ran after %.0f ms", (g_get_monotonic_time() - start) / 1000.0);
	result(ok, "stray CFRunLoopStop()", text);
	g_free(text);
	g_main_loop_unref(loop);
}

static gboolean
make_objects(gpointer data)
{
	ui_autorelease(1000);
	return count_down(data);
}

static void
test_pools(void)
{
	Count count;
	gchar *text;
	gint left;

	count.loop = g_main_loop_new(NULL, FALSE);
	count.left = 100;
	g_idle_add(make_objects, &count);
	run_loop(count.loop, 10);
	left = ui_autoreleased();
	text = g_strdup_printf("%d of 100000 autoreleased objects left", left);
	/* g_main_loop_run() is called by main(): the last turn is still there */
	result(left <= 2000, "autorelease pools", text);
	g_free(text);
	g_main_loop_unref(count.loop);
}

/* --- the screen --- */

typedef struct {
	gint64 last;
	gint64 gap;
	guint ticks;
	gboolean log;
	gchar *state;
} Pulse;

static gboolean
pulse(gpointer data)
{
	Pulse *self = data;
	gint64 now = g_get_monotonic_time();
	gint64 gap = now - self->last;

	if (self->last != 0) {
		self->gap = MAX(self->gap, gap);
		if (self->log && gap > 50000)
			say("gap of %.0f ms", gap / 1000.0);
	}
	self->last = now;
	self->ticks++;
	if (self->log) {
		gchar *state = ui_state();

		if (g_strcmp0(state, self->state) != 0)
			say("state: %s", state);
		g_free(self->state);
		self->state = state;
		if (self->ticks % 100 == 0)
			say("%u ticks, longest gap %.0f ms", self->ticks, self->gap / 1000.0);
	}
	return G_SOURCE_CONTINUE;
}

static void
test_screens(void)
{
	GMainLoop *loop = g_main_loop_new(NULL, FALSE);
	guint i;

	for (i = 0; i < 6; i++) {
		static const gchar *const names[] = { "still", "sheet opens", "sheet is open", "sheet closes",
			"turn to landscape", "turn back" };
		Pulse beat;
		gint64 start = g_get_monotonic_time();
		gboolean ok = TRUE;
		gchar *state;
		gchar *text;
		guint id;

		memset(&beat, 0, sizeof beat);
		id = g_timeout_add(10, pulse, &beat);
		if (i == 1 || i == 3) {
			ui_sheet(i == 1, finished, loop);
			ok = run_loop(loop, 5);
		} else {
			if (i >= 4)
				ui_rotate(i == 4);
			g_timeout_add(1500, quit_loop, loop);
			g_main_loop_run(loop);
		}
		g_source_remove(id);
		state = ui_state();
		text = g_strdup_printf("%.0f ms, %u ticks of 10 ms, longest gap %.0f ms, %s",
			(g_get_monotonic_time() - start) / 1000.0, beat.ticks, beat.gap / 1000.0, state);
		result(ok, names[i], text);
		g_free(text);
		g_free(state);
	}
	g_main_loop_unref(loop);
}

/* --- idling --- */

typedef struct {
	double cpu;
	guint64 wakeups;
	gint64 time;
} Usage;

static void
get_usage(Usage *usage)
{
	struct rusage self;
	task_power_info_data_t power;
	mach_msg_type_number_t count = TASK_POWER_INFO_COUNT;

	getrusage(RUSAGE_SELF, &self);
	memset(&power, 0, sizeof power);
	task_info(mach_task_self(), TASK_POWER_INFO, (task_info_t)&power, &count);
	usage->cpu = self.ru_utime.tv_sec + self.ru_stime.tv_sec + (self.ru_utime.tv_usec + self.ru_stime.tv_usec) / 1e6;
	usage->wakeups = power.task_interrupt_wakeups;
	usage->time = g_get_monotonic_time();
}

static void
test_idling(void)
{
	const gchar *text = g_getenv("LOOPTEST_SECONDS");
	guint seconds = text != NULL ? (guint)atoi(text) : 60;
	GMainLoop *loop = g_main_loop_new(NULL, FALSE);
	int fds[2];
	guint id;
	Usage before;
	Usage after;
	gchar *line;
	double share;

	/* let the start of the app end */
	g_timeout_add_seconds(5, quit_loop, loop);
	g_main_loop_run(loop);
	socketpair(AF_UNIX, SOCK_STREAM, 0, fds);
	id = g_unix_fd_add(fds[0], G_IO_IN, hung_up, loop);
	get_usage(&before);
	g_timeout_add_seconds(seconds, quit_loop, loop);
	g_main_loop_run(loop);
	get_usage(&after);
	g_source_remove(id);
	share = (after.cpu - before.cpu) / ((after.time - before.time) / 1e6) * 100;
	line = g_strdup_printf("%.4f%% of a core for %.0f s, %.0f ms in all, %" G_GUINT64_FORMAT " wakeups", share,
		(after.time - before.time) / 1e6, (after.cpu - before.cpu) * 1000, after.wakeups - before.wakeups);
	result(share < 1, "idling", line);
	g_free(line);
	g_main_loop_unref(loop);
}

/* --- directories --- */

static void
show_directories(void)
{
	gchar *path = g_build_filename(g_get_user_data_dir(), "starts", NULL);
	gchar *old = NULL;
	gchar *text;
	guint starts;

	say("data %s", g_get_user_data_dir());
	say("config %s", g_get_user_config_dir());
	say("state %s", g_get_user_state_dir());
	say("cache %s", g_get_user_cache_dir());
	result(strstr(g_get_user_data_dir(), "/Caches") == NULL && strstr(g_get_user_config_dir(), "/Caches") == NULL &&
		strstr(g_get_user_cache_dir(), "/Library/Caches") != NULL, "directories", "only the cache is in Caches");
	g_file_get_contents(path, &old, NULL, NULL);
	starts = old != NULL ? (guint)atoi(old) + 1 : 1;
	text = g_strdup_printf("%u", starts);
	g_mkdir_with_parents(g_get_user_data_dir(), 0700);
	result(g_file_set_contents(path, text, -1, NULL), "starts with this data", text);
	g_free(text);
	g_free(old);
	g_free(path);
}

static gboolean
run_tests(gpointer data)
{
	const gchar *what = data;
	Pulse *beat;

	if (g_str_equal(what, "watch")) {
		beat = g_new0(Pulse, 1);
		beat->log = TRUE;
		g_timeout_add(10, pulse, beat);
		return G_SOURCE_REMOVE;
	}
	if (g_str_equal(what, "screens")) {
		test_screens();
	} else if (g_str_equal(what, "idle")) {
		test_idling();
	} else if (g_str_equal(what, "basic")) {
		guint from;

		test_timers();
		test_idle_source();
		test_socket(NULL, "socket");
		g_thread_join(g_thread_new("alone", socket_alone, NULL));
		test_threads();
		test_nested();
		test_reused();
		test_many();
		test_hang_up();
		for (from = 0; from < UI_N_FROM; from++)
			test_added(from);
		test_glib_in_uikit();
		test_foreign();
		test_stray_stop();
	}
	say("%d failed", failures);
	g_main_loop_quit(main_loop);
	return G_SOURCE_REMOVE;
}

int
main(
	int	argc,
	char	**argv
)
{
	const gchar *what = g_getenv("LOOPTEST");

	started = g_get_monotonic_time();
	if (what == NULL)
		what = "basic";
	say("%s: %s, %d argument(s)", argv[0], what, argc);
	show_directories();
	if (g_str_equal(what, "quit"))
		return 3;
	ui_start(write_log);
	if (g_str_equal(what, "plain")) {
		ui_log_gaps();
		return 0;
	}
	main_loop = g_main_loop_new(NULL, FALSE);
	if (g_str_equal(what, "basic"))
		test_pools();
	g_timeout_add(1000, run_tests, (gpointer)what);
	g_main_loop_run(main_loop);
	g_main_loop_unref(main_loop);
	return failures > 0;
}
