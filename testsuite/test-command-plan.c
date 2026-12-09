/* test-command-plan.c
 *
 * Copyright 2026 Christian Hergert <christian@sourceandstack.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "config.h"

#include <unistd.h>

#include <glib/gstdio.h>

#include "ptyxis-command-plan-private.h"

gint64
ptyxis_application_get_default_rlimit_nofile (void)
{
  return 0;
}

static void
test_actions (void)
{
  g_autoptr(GVariantDict) options = g_variant_dict_new (NULL);
  g_autoptr(PtyxisCommandPlan) plan = NULL;

  plan = _ptyxis_command_plan_new (options, g_get_home_dir (), NULL);
  g_assert_nonnull (plan);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_ACTIVATE);

  g_variant_dict_insert (options, "title", "s", "A title");
  g_clear_pointer (&plan, _ptyxis_command_plan_free);
  plan = _ptyxis_command_plan_new (options, "/tmp", NULL);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_WINDOW);

  g_variant_dict_remove (options, "title");
  g_variant_dict_insert_value (options,
                               "working-directory",
                               g_variant_new_bytestring ("/tmp/another"));
  g_clear_pointer (&plan, _ptyxis_command_plan_free);
  plan = _ptyxis_command_plan_new (options, "/tmp", NULL);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_WINDOW);

  g_variant_dict_insert (options, "tab", "b", TRUE);
  g_clear_pointer (&plan, _ptyxis_command_plan_free);
  plan = _ptyxis_command_plan_new (options, "/tmp", NULL);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_TAB);

  g_clear_pointer (&options, g_variant_dict_unref);
  options = g_variant_dict_new (NULL);
  g_variant_dict_insert (options, "preferences", "b", TRUE);
  g_clear_pointer (&plan, _ptyxis_command_plan_free);
  plan = _ptyxis_command_plan_new (options, "/tmp", NULL);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_PREFERENCES);
}

static void
test_caller_cwd (void)
{
  g_autoptr(GVariantDict) options = g_variant_dict_new (NULL);
  g_autoptr(PtyxisCommandPlan) plan = NULL;
  g_autoptr(GError) error = NULL;
  g_autofree char *tmpdir = NULL;
  g_autofree char *home_link = NULL;
  g_autofree char *expected = NULL;

  /* No caller directory, just activate */
  plan = _ptyxis_command_plan_new (options, NULL, NULL);
  g_assert_nonnull (plan);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_ACTIVATE);

  /* Spawned from $HOME (such as from an app launcher), just activate */
  g_clear_pointer (&plan, _ptyxis_command_plan_free);
  plan = _ptyxis_command_plan_new (options, g_get_home_dir (), NULL);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_ACTIVATE);

  /* A missing directory is not something we can open, just activate */
  g_clear_pointer (&plan, _ptyxis_command_plan_free);
  plan = _ptyxis_command_plan_new (options, "/this/directory/does/not/exist", NULL);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_ACTIVATE);

  /* Spawned from another directory with no arguments (such as Dolphin's
   * "Open Terminal Here"), open a new window in that directory.
   */
  tmpdir = g_dir_make_tmp ("ptyxis-test-XXXXXX", &error);
  g_assert_no_error (error);
  g_assert_nonnull (tmpdir);

  g_clear_pointer (&plan, _ptyxis_command_plan_free);
  plan = _ptyxis_command_plan_new (options, tmpdir, NULL);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_WINDOW);
  expected = g_filename_to_uri (tmpdir, NULL, NULL);
  g_assert_cmpstr (_ptyxis_command_plan_get_cwd_uri (plan), ==, expected);

  /* A symlink to $HOME (such as /home -> /var/home) is still $HOME */
  home_link = g_build_filename (tmpdir, "home", NULL);
  if (symlink (g_get_home_dir (), home_link) == 0)
    {
      g_clear_pointer (&plan, _ptyxis_command_plan_free);
      plan = _ptyxis_command_plan_new (options, home_link, NULL);
      g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_ACTIVATE);
      g_unlink (home_link);
    }

  /* Commands still get a command window */
  g_variant_dict_insert (options, "execute", "s", "true");
  g_clear_pointer (&plan, _ptyxis_command_plan_free);
  plan = _ptyxis_command_plan_new (options, tmpdir, NULL);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_COMMAND_WINDOW);

  g_rmdir (tmpdir);
}

static void
test_command (void)
{
  g_autoptr(GVariantDict) options = g_variant_dict_new (NULL);
  g_autoptr(PtyxisCommandPlan) plan = NULL;
  const char * const *argv;

  g_variant_dict_insert (options, "execute", "s", "printf '%s %s' one two");
  g_variant_dict_insert_value (options,
                               "working-directory",
                               g_variant_new_bytestring ("sub dir"));

  plan = _ptyxis_command_plan_new (options, "/tmp/base", NULL);
  g_assert_nonnull (plan);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_COMMAND_WINDOW);
  g_assert_cmpstr (_ptyxis_command_plan_get_cwd_uri (plan), ==, "file:///tmp/base/sub%20dir");

  argv = _ptyxis_command_plan_get_argv (plan);
  g_assert_cmpstr (argv[0], ==, "printf");
  g_assert_cmpstr (argv[1], ==, "%s %s");
  g_assert_cmpstr (argv[2], ==, "one");
  g_assert_cmpstr (argv[3], ==, "two");
  g_assert_null (argv[4]);

  g_variant_dict_insert (options, "new-window", "b", TRUE);
  g_clear_pointer (&plan, _ptyxis_command_plan_free);
  plan = _ptyxis_command_plan_new (options, "/tmp/base", NULL);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_WINDOW);
}

static void
test_absolute_directory (void)
{
  g_autoptr(GVariantDict) options = g_variant_dict_new (NULL);
  g_autoptr(PtyxisCommandPlan) plan = NULL;

  g_variant_dict_insert_value (options,
                               "working-directory",
                               g_variant_new_bytestring ("/tmp/a # b"));
  plan = _ptyxis_command_plan_new (options, "/tmp", NULL);

  g_assert_cmpstr (_ptyxis_command_plan_get_cwd_uri (plan), ==, "file:///tmp/a%20%23%20b");
}

static void
test_conflicts (void)
{
  g_autoptr(GVariantDict) options = g_variant_dict_new (NULL);
  g_autoptr(PtyxisCommandPlan) plan = NULL;
  g_autoptr(GError) error = NULL;

  g_variant_dict_insert (options, "tab-with-profile", "s", "uuid");
  g_variant_dict_insert (options, "new-window", "b", TRUE);
  plan = _ptyxis_command_plan_new (options, "/tmp", &error);
  g_assert_null (plan);
  g_assert_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);

  g_clear_pointer (&options, g_variant_dict_unref);
  options = g_variant_dict_new (NULL);
  g_clear_error (&error);
  g_variant_dict_insert (options, "preferences", "b", TRUE);
  g_variant_dict_insert (options, "execute", "s", "true");
  plan = _ptyxis_command_plan_new (options, "/tmp", &error);
  g_assert_null (plan);
  g_assert_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);

  g_clear_pointer (&options, g_variant_dict_unref);
  options = g_variant_dict_new (NULL);
  g_clear_error (&error);
  g_variant_dict_insert (options, "execute", "s", "'unclosed");
  plan = _ptyxis_command_plan_new (options, "/tmp", &error);
  g_assert_null (plan);
  g_assert_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
}

static void
test_restored_window (void)
{
  g_autoptr(GVariantDict) options = g_variant_dict_new (NULL);
  g_autoptr(PtyxisCommandPlan) plan = NULL;

  g_variant_dict_insert (options, "new-window", "b", TRUE);
  plan = _ptyxis_command_plan_new (options, "/tmp", NULL);

  g_assert_true (_ptyxis_command_plan_uses_restored_window (plan, TRUE, TRUE));
  g_assert_false (_ptyxis_command_plan_uses_restored_window (plan, FALSE, TRUE));
  g_assert_false (_ptyxis_command_plan_uses_restored_window (plan, TRUE, FALSE));

  g_variant_dict_insert (options, "title", "s", "New title");
  g_clear_pointer (&plan, _ptyxis_command_plan_free);
  plan = _ptyxis_command_plan_new (options, "/tmp", NULL);

  g_assert_false (_ptyxis_command_plan_uses_restored_window (plan, TRUE, TRUE));
}

static void
test_restored_tab (void)
{
  g_autoptr(GVariantDict) options = g_variant_dict_new (NULL);
  g_autoptr(PtyxisCommandPlan) plan = NULL;

  /* An implied window adds a tab to the restored session window */
  g_variant_dict_insert_value (options,
                               "working-directory",
                               g_variant_new_bytestring ("/tmp"));
  plan = _ptyxis_command_plan_new (options, "/tmp", NULL);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_WINDOW);
  g_assert_true (_ptyxis_command_plan_adds_restored_tab (plan, TRUE, TRUE));
  g_assert_false (_ptyxis_command_plan_adds_restored_tab (plan, FALSE, TRUE));
  g_assert_false (_ptyxis_command_plan_adds_restored_tab (plan, TRUE, FALSE));

  /* As does the caller's working directory with no options */
  g_clear_pointer (&options, g_variant_dict_unref);
  options = g_variant_dict_new (NULL);
  g_clear_pointer (&plan, _ptyxis_command_plan_free);
  plan = _ptyxis_command_plan_new (options, "/tmp", NULL);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_WINDOW);
  g_assert_true (_ptyxis_command_plan_adds_restored_tab (plan, TRUE, TRUE));

  /* But --new-window always gets its own window */
  g_variant_dict_insert (options, "new-window", "b", TRUE);
  g_variant_dict_insert_value (options,
                               "working-directory",
                               g_variant_new_bytestring ("/tmp"));
  g_clear_pointer (&plan, _ptyxis_command_plan_free);
  plan = _ptyxis_command_plan_new (options, "/tmp", NULL);
  g_assert_cmpint (_ptyxis_command_plan_get_action (plan), ==, PTYXIS_COMMAND_ACTION_WINDOW);
  g_assert_false (_ptyxis_command_plan_adds_restored_tab (plan, TRUE, TRUE));
}

int
main (int   argc,
      char *argv[])
{
  g_test_init (&argc, &argv, NULL);

  g_test_add_func ("/command-plan/actions", test_actions);
  g_test_add_func ("/command-plan/caller-cwd", test_caller_cwd);
  g_test_add_func ("/command-plan/command", test_command);
  g_test_add_func ("/command-plan/absolute-directory", test_absolute_directory);
  g_test_add_func ("/command-plan/conflicts", test_conflicts);
  g_test_add_func ("/command-plan/restored-window", test_restored_window);
  g_test_add_func ("/command-plan/restored-tab", test_restored_tab);

  return g_test_run ();
}
