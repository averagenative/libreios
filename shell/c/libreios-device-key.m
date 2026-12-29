/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* libreios-device-key.m - see libreios-device-key.h
 *
 * Each alias has up to two keys in the Secure Enclave: one that asks for the
 * person, and one, from a time without a passcode, that asks for nobody. The
 * sealed bytes begin with a mark that says which. The rest is ECIES with
 * AES-GCM as the Security framework does it.
 */

#define __STDC_WANT_LIB_EXT1__ 1

#import "libreios-device-key.h"

#import <LocalAuthentication/LocalAuthentication.h>
#import <Security/Security.h>
#import <UIKit/UIKit.h>

#include <string.h>

#define MARK_SIZE 4
static const char mark_asks[MARK_SIZE + 1] = "LKa1", mark_open[MARK_SIZE + 1] = "LKo1";

#define ALGORITHM kSecKeyAlgorithmECIESEncryptionCofactorVariableIVX963SHA256AESGCM

typedef struct {
	gchar		*alias;
	gchar		*title;
	GBytes		*input;
} Job;

typedef struct {
	GBytes		*bytes;
	gboolean	 outdated;
} Answer;

typedef struct {
	gsize	length;
	guchar	data[];
} Secret;

static void
job_free(gpointer data)
{
	Job *job = data;

	g_free(job->alias);
	g_free(job->title);
	g_bytes_unref(job->input);
	g_free(job);
}

static void
answer_free(gpointer data)
{
	Answer *answer = data;

	g_clear_pointer(&answer->bytes, g_bytes_unref);
	g_free(answer);
}

static void
secret_free(gpointer data)
{
	Secret *secret = data;

	memset_s(secret->data, secret->length, 0, secret->length);
	g_free(secret);
}

/* PREFIX, then BYTES */
static void
return_bytes(
	GTask		*task,
	const char	*prefix,
	NSData		*bytes,
	gboolean	outdated
)
{
	gsize before = strlen(prefix), length = before + bytes.length;
	Secret *secret = g_malloc0(sizeof(Secret) + length);
	Answer *answer = g_new0(Answer, 1);

	secret->length = length;
	memcpy(secret->data, prefix, before);
	memcpy(secret->data + before, bytes.bytes, bytes.length);
	answer->bytes = g_bytes_new_with_free_func(secret->data, length, secret_free, secret);
	answer->outdated = outdated;
	g_task_return_pointer(task, answer, answer_free);
}

static gboolean
drop(gpointer task)
{
	g_object_unref(task);
	return G_SOURCE_REMOVE;
}

/* The last reference to the window can be that of the task, and GTK frees it
 * only in its own thread. */
static void
release(GTask *task)
{
	GSource *source = g_idle_source_new();

	g_source_set_callback(source, drop, task, NULL);
	g_source_attach(source, g_task_get_context(task));
	g_source_unref(source);
}

static BOOL
has_passcode(void)
{
	return [[LAContext new] canEvaluatePolicy:LAPolicyDeviceOwnerAuthentication error:nil];
}

static NSMutableDictionary *
key_query(
	Job	*job,
	BOOL	asks
)
{
	NSString *tag = [NSString stringWithFormat:@"libreios.device-key.%s.%s", asks ? "asks" : "open", job->alias];

	return [@{
		(__bridge id)kSecClass: (__bridge id)kSecClassKey,
		(__bridge id)kSecAttrKeyClass: (__bridge id)kSecAttrKeyClassPrivate,
		(__bridge id)kSecAttrApplicationTag: [tag dataUsingEncoding:NSUTF8StringEncoding],
	} mutableCopy];
}

/* CONTEXT has the answer of the person, or is nil */
static id
find_key(
	Job		*job,
	BOOL		asks,
	LAContext	*context,
	OSStatus	*status
)
{
	NSMutableDictionary *query = key_query(job, asks);
	CFTypeRef key = NULL;

	query[(__bridge id)kSecReturnRef] = @YES;
	if (context != nil)
		query[(__bridge id)kSecUseAuthenticationContext] = context;
	*status = SecItemCopyMatching((__bridge CFDictionaryRef)query, &key);
	return CFBridgingRelease(key);
}

static id
make_key(
	Job	*job,
	BOOL	asks,
	NSError	**error
)
{
	SecAccessControlCreateFlags flags = kSecAccessControlPrivateKeyUsage | (asks ? kSecAccessControlUserPresence : 0);
	/* iOS destroys the first kind when the passcode is turned off */
	CFStringRef when = asks ? kSecAttrAccessibleWhenPasscodeSetThisDeviceOnly :
		kSecAttrAccessibleWhenUnlockedThisDeviceOnly;
	NSMutableDictionary *about = [@{
		(__bridge id)kSecAttrKeyType: (__bridge id)kSecAttrKeyTypeECSECPrimeRandom,
		(__bridge id)kSecAttrKeySizeInBits: @256,
		(__bridge id)kSecAttrTokenID: (__bridge id)kSecAttrTokenIDSecureEnclave,
	} mutableCopy];
	CFErrorRef problem = NULL;
	id access, key;

#if TARGET_OS_SIMULATOR
	/* it has no passcode, and on some Macs no Secure Enclave */
	when = kSecAttrAccessibleWhenUnlockedThisDeviceOnly;
	flags = 0;
	[about removeObjectForKey:(__bridge id)kSecAttrTokenID];
#endif
	access = CFBridgingRelease(SecAccessControlCreateWithFlags(NULL, when, flags, &problem));
	if (access == nil) {
		*error = CFBridgingRelease(problem);
		return nil;
	}
	about[(__bridge id)kSecPrivateKeyAttrs] = @{
		(__bridge id)kSecAttrIsPermanent: @YES,
		(__bridge id)kSecAttrApplicationTag: key_query(job, asks)[(__bridge id)kSecAttrApplicationTag],
		(__bridge id)kSecAttrAccessControl: access,
	};
	key = CFBridgingRelease(SecKeyCreateRandomKey((__bridge CFDictionaryRef)about, &problem));
	if (key == nil)
		*error = CFBridgingRelease(problem);
	return key;
}

static void
return_problem(
	GTask		*task,
	NSError		*problem,
	const char	*what
)
{
	g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "%s: %s", what,
		problem != nil ? problem.localizedDescription.UTF8String : "iOS gave no reason");
}

/* In a thread: the Keychain can take its time. */
static void
seal(GTask *task)
{
	Job *job = g_task_get_task_data(task);
	NSData *secret = [NSData dataWithBytesNoCopy:(void *)g_bytes_get_data(job->input, NULL)
		length:g_bytes_get_size(job->input) freeWhenDone:NO];
	BOOL asks = has_passcode();
	NSError *problem = nil;
	CFErrorRef failure = NULL;
	OSStatus status;
	id key = find_key(job, asks, nil, &status), public;
	NSData *sealed;

	if (key == nil && status == errSecItemNotFound)
		key = make_key(job, asks, &problem);
	if (key == nil) {
		if (problem == nil)
			problem = [NSError errorWithDomain:NSOSStatusErrorDomain code:status userInfo:nil];
		return_problem(task, problem, "No key");
		return;
	}
	public = CFBridgingRelease(SecKeyCopyPublicKey((__bridge SecKeyRef)key));
	sealed = public == nil ? nil : CFBridgingRelease(SecKeyCreateEncryptedData((__bridge SecKeyRef)public,
		ALGORITHM, (__bridge CFDataRef)secret, &failure));
	if (sealed == nil)
		return_problem(task, CFBridgingRelease(failure), "Could not seal");
	else
		return_bytes(task, asks ? mark_asks : mark_open, sealed, FALSE);
}

/* In a thread. CONTEXT is nil for a key that asks for nobody. */
static void
unseal(
	GTask		*task,
	LAContext	*context
)
{
	Job *job = g_task_get_task_data(task);
	gsize length;
	const guchar *bytes = g_bytes_get_data(job->input, &length);
	NSData *sealed = [NSData dataWithBytes:bytes + MARK_SIZE length:length - MARK_SIZE];
	OSStatus status;
	id key = find_key(job, context != nil, context, &status);
	CFErrorRef failure = NULL;
	NSError *problem;
	NSData *secret;

	if (key == nil) {
		g_task_return_new_error(task, G_IO_ERROR,
			status == errSecItemNotFound ? G_IO_ERROR_NOT_FOUND : G_IO_ERROR_FAILED,
			"The key of the secret is not there (%d)", (int)status);
		return;
	}
	secret = CFBridgingRelease(SecKeyCreateDecryptedData((__bridge SecKeyRef)key, ALGORITHM,
		(__bridge CFDataRef)sealed, &failure));
	if (secret != nil) {
		return_bytes(task, "", secret, context == nil && has_passcode());
		memset_s((void *)secret.bytes, secret.length, 0, secret.length);
		/* an older copy that asks for nobody must not open any more */
		if (context != nil)
			SecItemDelete((__bridge CFDictionaryRef)key_query(job, NO));
		return;
	}
	problem = CFBridgingRelease(failure);
	if ([problem.domain isEqualToString:LAErrorDomain] || problem.code == errSecUserCanceled ||
		problem.code == errSecAuthFailed)
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_CANCELLED, "Not unlocked");
	else if (problem.code == errSecInteractionNotAllowed)
		return_problem(task, problem, "The phone is locked");
	else
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
			"The key does not open the secret: %s", problem.localizedDescription.UTF8String);
}

static void
in_thread(dispatch_block_t work)
{
	dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), work);
}

static void
ask(GTask *task)
{
	Job *job = g_task_get_task_data(task);
	LAContext *context = [LAContext new];

	[context evaluatePolicy:LAPolicyDeviceOwnerAuthentication localizedReason:@(job->title)
		reply:^(BOOL allowed, NSError *problem) {
		if (allowed) {
			unseal(task, context);
		} else if (problem.code == LAErrorPasscodeNotSet) {
			g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
				"The phone has no passcode any more, and the key went with it");
		} else if (problem.code == LAErrorUserCancel || problem.code == LAErrorAppCancel ||
			problem.code == LAErrorSystemCancel || problem.code == LAErrorUserFallback ||
			problem.code == LAErrorAuthenticationFailed) {
			g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_CANCELLED, "Not unlocked");
		} else {
			return_problem(task, problem, "Could not ask");
		}
		release(task);
	}];
}

/* iOS asks only for an app that is in front, which it is not yet when the
 * program has just started. */
static void
ask_in_front(GTask *task)
{
	__block id observer;

	if (UIApplication.sharedApplication.applicationState == UIApplicationStateActive) {
		ask(task);
		return;
	}
	observer = [NSNotificationCenter.defaultCenter addObserverForName:UIApplicationDidBecomeActiveNotification
		object:nil queue:nil usingBlock:^(NSNotification *notification) {
		(void)notification;
		[NSNotificationCenter.defaultCenter removeObserver:observer];
		observer = nil;
		ask(task);
	}];
}

/* NULL when the answer is there already */
static GTask *
start(
	gpointer		window,
	const gchar		*alias,
	const gchar		*title,
	GBytes			*input,
	GCancellable		*cancellable,
	GAsyncReadyCallback	callback,
	gpointer		user_data
)
{
	GTask *task = g_task_new(window, cancellable, callback, user_data);
	Job *job = g_new0(Job, 1);

	job->alias = g_strdup(alias);
	job->title = g_strdup(title);
	job->input = g_bytes_ref(input);
	g_task_set_source_tag(task, start);
	g_task_set_task_data(task, job, job_free);
	/* iOS ends a program that uses Face ID without it */
	if ([NSBundle.mainBundle objectForInfoDictionaryKey:@"NSFaceIDUsageDescription"] == nil)
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "app.face_id is not in libreios.yaml");
	else if (!g_task_return_error_if_cancelled(task))
		return task;
	g_object_unref(task);
	return NULL;
}

void
libreios_device_key_seal_async(
	gpointer		window,
	const gchar		*alias,
	const gchar		*title,
	GBytes			*secret,
	GCancellable		*cancellable,
	GAsyncReadyCallback	callback,
	gpointer		user_data
)
{
	GTask *task;

	g_return_if_fail(window == NULL || G_IS_OBJECT(window));
	g_return_if_fail(alias != NULL && title != NULL && secret != NULL);
	task = start(window, alias, title, secret, cancellable, callback, user_data);
	if (task == NULL)
		return;
	in_thread(^{
		seal(task);
		release(task);
	});
}

void
libreios_device_key_open_async(
	gpointer		window,
	const gchar		*alias,
	const gchar		*title,
	GBytes			*sealed,
	GCancellable		*cancellable,
	GAsyncReadyCallback	callback,
	gpointer		user_data
)
{
	GTask *task;
	const guchar *bytes;
	gsize length;
	BOOL asks;

	g_return_if_fail(window == NULL || G_IS_OBJECT(window));
	g_return_if_fail(alias != NULL && title != NULL && sealed != NULL);
	task = start(window, alias, title, sealed, cancellable, callback, user_data);
	if (task == NULL)
		return;
	bytes = g_bytes_get_data(sealed, &length);
	asks = length > MARK_SIZE && memcmp(bytes, mark_asks, MARK_SIZE) == 0;
	if (!asks && (length <= MARK_SIZE || memcmp(bytes, mark_open, MARK_SIZE) != 0)) {
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "This is no sealed secret");
		g_object_unref(task);
		return;
	}
	in_thread(^{
		OSStatus status;

		/* no question for a secret that nothing opens */
		if (find_key(g_task_get_task_data(task), asks, nil, &status) == nil && status == errSecItemNotFound) {
			g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
				"The key of the secret is not on this phone");
			release(task);
		} else if (asks) {
			dispatch_async(dispatch_get_main_queue(), ^{ ask_in_front(task); });
		} else {
			unseal(task, nil);
			release(task);
		}
	});
}

GBytes *
libreios_device_key_finish(
	gpointer	window,
	GAsyncResult	*result,
	gboolean	*outdated,
	GError		**error
)
{
	Answer *answer;
	GBytes *bytes;

	g_return_val_if_fail(g_task_is_valid(result, window), NULL);
	answer = g_task_propagate_pointer(G_TASK(result), error);
	if (answer == NULL)
		return NULL;
	if (outdated != NULL)
		*outdated = answer->outdated;
	bytes = g_steal_pointer(&answer->bytes);
	answer_free(answer);
	return bytes;
}
