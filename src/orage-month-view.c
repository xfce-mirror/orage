/*
 * Copyright (c) 2025-2026 Erkki Moorits
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2, or (at your option)
 * any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the
 *     Free Software Foundation
 *     51 Franklin Street, 5th Floor
 *     Boston, MA 02110-1301 USA
 */

#include "orage-month-view.h"

#include "functions.h"
#include "orage-event.h"
#include "orage-i18n.h"
#include "orage-month-cell.h"
#include "orage-time-utils.h"

#include <gtk/gtk.h>

#define MONTH_VIEW_FIRST_DAY_OF_WEEK_PROPERTY "fist-day-of-week"
#define CSS_MONTH_HEADER "orage-month-header"
#define CSS_MONTH_HEADER_LAST_ROW "orage-month-header-last-row"
#define CSS_MONTH_HEADER_LAST_COLUMN "orage-month-header-last-column"

struct _OrageMonthView
{
    GtkBox parent;

    GtkWidget *main_box;
    GtkWidget *month_grid;
    GtkWidget *month_label;
    GtkWidget *label_weekday[7];
    GtkWidget *label_week_nr[6];
    OrageMonthCell *month_cell[6][7];
    GtkWidget *header;

    GDateTime *date;
    FirstDayOfWeek first_weekday;
    FirstDayOfWeek first_weekday2;
};

G_DEFINE_TYPE (OrageMonthView, orage_month_view, GTK_TYPE_BOX)

enum
{
    PROP_0,
    MONTH_VIEW_FIRST_DAY_OF_WEEK,
    N_PROPS
};

enum
{
    SIGNAL_DATE_SELECTED,
    SIGNAL_DATE_SELECTED_RIGHT_CLICKED,
    SIGNAL_DATE_SELECTED_DOUBLE_CLICKED,
    SIGNAL_RELOAD_REQUESTED,
    N_SIGNALS
};

static GParamSpec *properties[N_PROPS] = {NULL};
static guint signals[N_SIGNALS] = {0};

static FirstDayOfWeek to_first_weekday (const FirstDayOfWeek first_day)
{
    gint first_weekday;

    if (first_day != BY_LOCALE)
        return first_day;

    first_weekday = orage_get_first_weekday ();

    return (first_weekday == 6) ? SUNDAY : MONDAY;
}

static void orage_month_view_select_all (OrageMonthView *self,
                                         const gboolean selected)
{
    guint row;
    guint col;

    for (row = 0; row < 6; row++)
    {
        for (col = 0; col < 7; col++)
        {
            orage_month_cell_set_selected (self->month_cell[row][col],
                                           selected);
        }
    }
}

static void on_month_cell_clicked (OrageMonthCell *cell, gpointer user_data)
{
    orage_month_view_select_all ((OrageMonthView *)user_data, FALSE);
    orage_month_cell_set_selected (cell, TRUE);

    GDateTime *gdt = orage_month_cell_get_date (cell);
    g_signal_emit (user_data, signals[SIGNAL_DATE_SELECTED], 0, gdt);
    g_date_time_unref (gdt);
}

static void on_month_cell_right_clicked (OrageMonthCell *cell,
                                         gpointer user_data)
{
    orage_month_view_select_all ((OrageMonthView *)user_data, FALSE);
    orage_month_cell_set_selected (cell, TRUE);

    GDateTime *gdt = orage_month_cell_get_date (cell);
    g_signal_emit (user_data, signals[SIGNAL_DATE_SELECTED_RIGHT_CLICKED], 0,
                   gdt);
    g_date_time_unref (gdt);
}

static void on_month_cell_double_clicked (OrageMonthCell *cell,
                                          gpointer user_data)
{
    GDateTime *gdt = orage_month_cell_get_date (cell);
    g_signal_emit (user_data, signals[SIGNAL_DATE_SELECTED_DOUBLE_CLICKED], 0,
                   gdt);
    g_date_time_unref (gdt);
}

static void on_date_dialog_response (GtkDialog *dialog,
                                     gint response_id,
                                     gpointer user_data)
{
    GDateTime *gdt;
    GtkWidget *calendar = NULL;
    GtkWidget *content_area;
    GList *children;

    if (response_id == GTK_RESPONSE_OK)
    {
        content_area = gtk_dialog_get_content_area (dialog);
        children = gtk_container_get_children (GTK_CONTAINER (content_area));

        if (children)
        {
            /* Currently we have only one children, we don't need to search
             * calendar.
             */
            calendar = GTK_WIDGET (children->data);
        }

        if (calendar)
        {
            gdt = orage_calendar_get_date (GTK_CALENDAR (calendar), 0, 0);
            orage_month_view_set_month ((OrageMonthView *)user_data, gdt);
        }
        else
            g_error ("no calendar component found in dialog");
    }

    gtk_widget_destroy (GTK_WIDGET (dialog));
}

static gboolean on_date_label_clicked (G_GNUC_UNUSED GtkWidget *widget,
                                       GdkEventButton *event,
                                       gpointer user_data)
{
    GtkWidget *toplevel;
    GtkWidget *calendar;
    GtkWidget *dialog;
    GtkWindow *parent;

    if ((event->type == GDK_BUTTON_PRESS) && (event->button == 1))
    {
        toplevel = gtk_widget_get_toplevel ((GtkWidget *)user_data);
        parent = GTK_IS_WINDOW (toplevel) ? GTK_WINDOW (toplevel) : NULL;

        dialog = gtk_dialog_new_with_buttons (_("Pick the date"),
                                              parent,
                                              GTK_DIALOG_MODAL,
                                              "_OK", GTK_RESPONSE_OK,
                                              "_Cancel", GTK_RESPONSE_CANCEL,
                                              NULL);
        calendar = gtk_calendar_new ();
        gtk_container_add (
            GTK_CONTAINER (gtk_dialog_get_content_area (GTK_DIALOG (dialog))),
            calendar);

        g_signal_connect (dialog, "response",
                          G_CALLBACK (on_date_dialog_response), user_data);

        gtk_widget_show_all (dialog);
    }

    return TRUE;
}

static gboolean on_mouse_scroll_event (GtkWidget *widget,
                                       GdkEventScroll *event,
                                       gpointer user_data)
{
    OrageMonthView *self = ORAGE_MONTH_VIEW (widget);
    gint days_to_add = 0;
    gdouble x;
    gdouble y;

    switch (event->direction)
    {
        case GDK_SCROLL_UP:
            days_to_add = 1;
            break;

        case GDK_SCROLL_DOWN:
            days_to_add = -1;
            break;

        case GDK_SCROLL_LEFT:
            break;

        case GDK_SCROLL_RIGHT:
            break;

        case GDK_SCROLL_SMOOTH:
            gdk_event_get_scroll_deltas ((GdkEvent *)event, &x, &y);
            if (y > 0)
                days_to_add = 1;
            else if (y < 0)
                days_to_add = -1;

            break;

        default:
            break;
    }

    if (days_to_add)
    {
        GDateTime *gdt = g_date_time_add_days (self->date, days_to_add);
        orage_month_view_mark_date (self, gdt);
        g_signal_emit (user_data, signals[SIGNAL_DATE_SELECTED], 0, gdt);
        g_date_time_unref (gdt);
    }

    return GDK_EVENT_STOP;
}

static GDateTime *orage_month_view_get_first_day_of_month (OrageMonthView *self)
{
    GDateTime *gdt = self->date;

    return g_date_time_new_local (g_date_time_get_year (gdt),
                                  g_date_time_get_month (gdt), 1, 0, 0, 0);
}

static void orage_month_view_update_month_label (OrageMonthView *self)
{
    gchar *text;
    gchar *final_text;
    gunichar first_char;
    gunichar upper_char;
    const gchar *rest;
    gchar first_char_str[6] = {0};

    /* TRANSLATORS: "%B %Y" is used to display the month and year in the
     * calendar month view page, in "month year" format (for example,
     * "January 2025"). To use the "year month" format (e.g., "2025 January"),
     * use "%Y %B" instead.
     */
    text = g_date_time_format (self->date, _("%B %Y"));

    /* Ensure that first char is always upper-case. */
    first_char = g_utf8_get_char (text);
    upper_char = g_unichar_toupper (first_char);
    g_unichar_to_utf8 (upper_char, first_char_str);
    rest = g_utf8_next_char (text);
    final_text = g_strconcat (first_char_str, rest, NULL);
    g_free (text);

    gtk_label_set_text (GTK_LABEL (self->month_label), final_text);
    g_free (final_text);
}

/**
 * orage_month_view_constructed:
 * @object: a newly created #OrageMonthView instance
 *
 * Instance initialization hook for #OrageMonthView.
 *
 * This function is called automatically by the GObject construction
 * process after all construction properties have been set. It is
 * responsible for finalizing the widget’s initialization so that the
 * object is in a consistent and usable state.
 *
 * The following steps are performed:
 * - Update the localized day names shown in the month view header.
 * - Update internal variable fields that depend on construction-time
 *   properties.
 * - Chain up to the parent class implementation to complete GObject
 *   construction.
 *
 * After chaining up to the parent’s #GObjectClass.constructed() method,
 * it is safe to emit signals (such as #OrageMonthView::reload-requested)
 * because the object and all of its base classes are guaranteed to be
 * fully constructed.
 *
 * This method should not be called directly; it is invoked as part of
 * the standard GObject lifecycle.
 */
static void orage_month_view_update_week_nr_cells (OrageMonthView *self)
{
    gchar *cell_text;
    guint row;
    GDateTime *gdt;
    GDateTime *cell_date;
    GtkLabel *cell;

    gdt = orage_month_view_get_first_day_of_month (self);

    for (row = 0; row < 6; row++)
    {
        cell = GTK_LABEL (self->label_week_nr[row]);
        cell_date = g_date_time_add_weeks (gdt, row);
        cell_text = g_date_time_format (cell_date, "%V");
        gtk_label_set_text (cell, cell_text);
        g_free (cell_text);
        g_date_time_unref (cell_date);
    }

    g_date_time_unref (gdt);
}

static void orage_month_view_update_day_names (OrageMonthView *self)
{
    const gchar *day_name[] =
    {
        _("Monday"), _("Tuesday"), _("Wednesday"), _("Thursday"), _("Friday"),
        _("Saturday"), _("Sunday")
    };

    guint col;

    if (self->first_weekday2 == SUNDAY)
    {
        gtk_label_set_text (GTK_LABEL (self->label_weekday[0]), day_name[6]);

        for (col = 0; col < 6; col++)
        {
            gtk_label_set_text (GTK_LABEL (self->label_weekday[col + 1]),
                                day_name[col]);
        }
    }
    else
    {
        for (col = 0; col < 7; col++)
        {
            gtk_label_set_text (GTK_LABEL (self->label_weekday[col]),
                                day_name[col]);
        }
    }
}

static void orage_month_view_update_variable_fields (OrageMonthView *self)
{
    orage_month_view_update_month_label (self);
    orage_month_view_reset_month_cells (self);
    orage_month_view_update_week_nr_cells (self);
}

static void orage_month_view_get_property (GObject *object,
                                           const guint prop_id,
                                           GValue *value,
                                           GParamSpec *pspec)
{
    const OrageMonthView *self = ORAGE_MONTH_VIEW (object);

    switch (prop_id)
    {
        case MONTH_VIEW_FIRST_DAY_OF_WEEK:
            g_value_set_int (value, (int)self->first_weekday);
            break;

        default:
            G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
            break;
    }
}

static void orage_month_view_set_property (GObject *object,
                                           const guint prop_id,
                                           const GValue *value,
                                           GParamSpec *pspec)
{
    OrageMonthView *self = ORAGE_MONTH_VIEW (object);

    switch (prop_id)
    {
        case MONTH_VIEW_FIRST_DAY_OF_WEEK:
            self->first_weekday = (FirstDayOfWeek)g_value_get_int (value);
            self->first_weekday2 = to_first_weekday (self->first_weekday);
            break;

        default:
            G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
    }
}

/** orage_month_view_constructed:
 *  @object: a newly created #OrageMonthView instance
 *
 *  Instance initialization hook for #OrageMonthView.
 *
 *  This function is called automatically by the GObject construction process
 *  after all construction properties have been set. It is responsible for
 *  finalizing the widget’s initialization so that the object is in a consistent
 *  and usable state.
 *
 *  After chaining up to the parent’s #GObjectClass.constructed() method, it is
 *  safe to emit signals (such as #OrageMonthView::reload-requested) because the
 *  object and all of its base classes are guaranteed to be fully constructed.
 *
 *  This method should not be called directly; it is invoked as part of the
 *  standard GObject lifecycle.
 */
static void orage_month_view_constructed (GObject *object)
{
    OrageMonthView *self = (OrageMonthView *)object;

    orage_month_view_update_day_names (self);
    orage_month_view_update_variable_fields (self);

    G_OBJECT_CLASS (orage_month_view_parent_class)->constructed (object);

    g_signal_emit (self, signals[SIGNAL_RELOAD_REQUESTED], 0);
}

static void orage_month_view_finalize (GObject *object)
{
    OrageMonthView *self = (OrageMonthView *)object;

    g_date_time_unref (self->date);

    G_OBJECT_CLASS (orage_month_view_parent_class)->finalize (object);
}

static void orage_month_view_class_init (OrageMonthViewClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->constructed = orage_month_view_constructed;
    object_class->finalize = orage_month_view_finalize;
    object_class->get_property = orage_month_view_get_property;
    object_class->set_property = orage_month_view_set_property;

    signals[SIGNAL_DATE_SELECTED] =
            g_signal_new ("date-selected",
                          G_TYPE_FROM_CLASS (klass),
                          G_SIGNAL_RUN_FIRST,
                          0, NULL, NULL,
                          g_cclosure_marshal_VOID__BOXED,
                          G_TYPE_NONE, 1,
                          G_TYPE_DATE_TIME);

    signals[SIGNAL_DATE_SELECTED_RIGHT_CLICKED] =
            g_signal_new ("date-selected-right-clicked",
                          G_TYPE_FROM_CLASS (klass),
                          G_SIGNAL_RUN_FIRST,
                          0, NULL, NULL,
                          g_cclosure_marshal_VOID__BOXED,
                          G_TYPE_NONE, 1,
                          G_TYPE_DATE_TIME);

    signals[SIGNAL_DATE_SELECTED_DOUBLE_CLICKED] =
            g_signal_new ("date-selected-double-clicked",
                          G_TYPE_FROM_CLASS (klass),
                          G_SIGNAL_RUN_FIRST,
                          0, NULL, NULL,
                          g_cclosure_marshal_VOID__BOXED,
                          G_TYPE_NONE, 1,
                          G_TYPE_DATE_TIME);

    signals[SIGNAL_RELOAD_REQUESTED] =
            g_signal_new ("reload-requested",
                          G_TYPE_FROM_CLASS (klass),
                          G_SIGNAL_RUN_FIRST,
                          0, NULL, NULL,
                          g_cclosure_marshal_VOID__VOID,
                          G_TYPE_NONE, 0);

    properties[MONTH_VIEW_FIRST_DAY_OF_WEEK] =
            g_param_spec_int (MONTH_VIEW_FIRST_DAY_OF_WEEK_PROPERTY,
                              MONTH_VIEW_FIRST_DAY_OF_WEEK_PROPERTY,
                              "First day of week",
                              MONDAY,
                              BY_LOCALE,
                              MONDAY,
                              G_PARAM_CONSTRUCT_ONLY | G_PARAM_READWRITE);

    g_object_class_install_properties (object_class, N_PROPS, properties);
}

static void orage_month_view_init (OrageMonthView *self)
{
    GtkStyleContext *style_context;
    GtkSizeGroup *weekday_group;
    GtkSizeGroup *date_group;
    GtkWidget *cell;
    GtkWidget *event_box;
    guint row;
    guint col;

    gtk_widget_set_name (GTK_WIDGET (self), "orage-month-view");

    self->date = g_date_time_new_now_utc ();
    self->first_weekday = MONDAY;
    self->first_weekday2 = self->first_weekday;

    weekday_group = gtk_size_group_new (GTK_SIZE_GROUP_HORIZONTAL);
    date_group = gtk_size_group_new (GTK_SIZE_GROUP_BOTH);

    self->main_box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 2);

    event_box = gtk_event_box_new ();
    self->month_label = gtk_label_new (NULL);
    gtk_container_add (GTK_CONTAINER (event_box), self->month_label);

    gtk_style_context_add_class (
        gtk_widget_get_style_context (self->month_label), "month-label");
    gtk_box_pack_start (GTK_BOX (self->main_box), event_box, FALSE, TRUE, 0);

    self->month_grid = gtk_grid_new ();
    g_object_set (self->month_grid, "hexpand", TRUE,
                                    "vexpand", TRUE,
                                    "halign", GTK_ALIGN_FILL,
                                    "valign", GTK_ALIGN_FILL,
                                    NULL);
    /* Setup title row. */
    cell = gtk_label_new (_("Week"));
    gtk_grid_attach (GTK_GRID (self->month_grid), cell, 0, 0, 1, 1);
    gtk_style_context_add_class (gtk_widget_get_style_context (cell),
                                 CSS_MONTH_HEADER);

    for (col = 0; col < 7; col++)
    {
        cell = gtk_label_new (NULL);
        g_object_set (cell, "hexpand", TRUE, "halign", GTK_ALIGN_FILL, NULL);
        gtk_size_group_add_widget (weekday_group, cell);
        gtk_grid_attach (GTK_GRID (self->month_grid), cell, col + 1, 0, 1, 1);
        style_context = gtk_widget_get_style_context (cell);
        gtk_style_context_add_class (style_context, CSS_MONTH_HEADER);
        if (col == 6)
        {
            gtk_style_context_add_class (style_context,
                                         CSS_MONTH_HEADER_LAST_COLUMN);
        }

        self->label_weekday[col] = cell;
    }

    g_object_unref (weekday_group);

    /* Setup date rows. */
    for (row = 0; row < 6; row++)
    {
        /* Setup week numbers. */
        cell = gtk_label_new (NULL);
        g_object_set (cell, "vexpand", TRUE, "valign", GTK_ALIGN_FILL, NULL);
        style_context = gtk_widget_get_style_context (cell);
        gtk_style_context_add_class (style_context, CSS_MONTH_HEADER);
        if (row == 5)
        {
            gtk_style_context_add_class (style_context,
                                         CSS_MONTH_HEADER_LAST_ROW);
        }

        gtk_grid_attach (GTK_GRID (self->month_grid), cell, 0, row + 1, 1, 1);
        self->label_week_nr[row] = cell;

        for (col = 1; col < 8; col++)
        {
            cell = orage_month_cell_new ();
            orage_month_cell_set_css_last (ORAGE_MONTH_CELL (cell),
                                           (row == 5), (col == 7));
            g_object_set (cell, "hexpand", FALSE,
                                "vexpand", FALSE,
                                "halign", GTK_ALIGN_FILL,
                                "valign", GTK_ALIGN_FILL,
                                NULL);
            gtk_size_group_add_widget (date_group, cell);
            gtk_grid_attach (GTK_GRID (self->month_grid), cell, col, row + 1,
                             1, 1);
            self->month_cell[row][col - 1] = ORAGE_MONTH_CELL (cell);

            g_signal_connect (cell, "clicked",
                              G_CALLBACK (on_month_cell_clicked), self);
            g_signal_connect (cell, "right-clicked",
                              G_CALLBACK (on_month_cell_right_clicked), self);
            g_signal_connect (cell, "double-clicked",
                              G_CALLBACK (on_month_cell_double_clicked), self);
        }
    }

    g_object_unref (date_group);
    gtk_box_pack_start (GTK_BOX (self->main_box), self->month_grid, TRUE, TRUE,
                        0);
    gtk_box_pack_start (GTK_BOX (&self->parent), self->main_box, TRUE, TRUE, 0);

    g_signal_connect (event_box, "button-press-event",
                      G_CALLBACK (on_date_label_clicked), self);
    g_signal_connect (self, "scroll-event",
                      G_CALLBACK (on_mouse_scroll_event), self);
}

GtkWidget *orage_month_view_new (const FirstDayOfWeek first_day)
{
    return g_object_new (ORAGE_MONTH_VIEW_TYPE,
                         MONTH_VIEW_FIRST_DAY_OF_WEEK_PROPERTY, first_day,
                         NULL);
}

void orage_month_view_reset_month_cells (OrageMonthView *self)
{
    OrageMonthCell *cell;
    GDateTime *cell_date;
    GDateTime *gdt;
    guint row;
    guint col;
    gint month;
    gint cell_month;
    gint offset;

    gdt = orage_month_view_get_first_day_of_month (self);
    month = g_date_time_get_month (gdt);
    offset = g_date_time_get_day_of_week (gdt)
           - (self->first_weekday2 == MONDAY ? 1 : 0);

    for (row = 0; row < 6; row++)
    {
        for (col = 0; col < 7; col++)
        {
            cell = self->month_cell[row][col];
            cell_date = g_date_time_add_days (gdt, row * 7 + col - offset);
            cell_month = g_date_time_get_month (cell_date);
            orage_month_cell_reset (cell);
            orage_month_cell_set_date (cell, cell_date);
            orage_month_cell_set_different_month (cell, month != cell_month);
            g_date_time_unref (cell_date);
        }
    }

    g_date_time_unref (gdt);
}

OrageMonthViewDateChange orage_month_view_set_month (OrageMonthView *self, GDateTime *gdt)
{
    if (orage_gdatetime_compare_year_month (self->date, gdt) == 0)
        return ORAGE_MONTH_VIEW_NO_CHANGE;

    g_date_time_unref (self->date);
    self->date = g_date_time_ref (gdt);

    orage_month_view_update_variable_fields (self);

    return ORAGE_MONTH_VIEW_MONTH_CHANGED;
}

GDateTime *orage_month_view_get_date (OrageMonthView *self)
{
    return self->date;
}

OrageMonthViewDateChange orage_month_view_mark_date (OrageMonthView *self,
                                                     GDateTime *gdt)
{
    guint row;
    guint col;
    OrageMonthCell *cell;
    GDateTime *gdt_tmp;
    gboolean selected;
    gboolean month_changed;

    if (orage_gdatetime_compare_date (self->date, gdt) == 0)
        return ORAGE_MONTH_VIEW_NO_CHANGE;

    month_changed = (orage_gdatetime_compare_year_month (self->date, gdt) != 0);

    g_date_time_unref (self->date);
    self->date = g_date_time_ref (gdt);

    if (month_changed)
        orage_month_view_update_variable_fields (self);

    for (row = 0; row < 6; row++)
    {
        for (col = 0; col < 7; col++)
        {
            cell = self->month_cell[row][col];
            gdt_tmp = orage_month_cell_get_date (cell);
            selected = (orage_gdatetime_compare_date (gdt_tmp, gdt) == 0);
            orage_month_cell_set_selected (cell, selected);
        }
    }

    return month_changed ? ORAGE_MONTH_VIEW_MONTH_CHANGED
                         : ORAGE_MONTH_VIEW_NO_CHANGE;
}

GDateTime *orage_month_view_get_first_date (OrageMonthView *self)
{
    return orage_month_cell_get_date (self->month_cell[0][0]);
}

GDateTime *orage_month_view_get_last_date (OrageMonthView *self)
{
    return orage_month_cell_get_date (self->month_cell[5][6]);
}

void orage_month_view_set_event (OrageMonthView *self, OrageEvent *event)
{
    guint row;
    guint col;
    gboolean date_found;
    OrageMonthCell *cell;
    GDateTime *next;
    GDateTime *gdt_start;
    GDateTime *gdt_end;

    gdt_start = g_date_time_ref (orage_event_get_date_start (event));
    gdt_end = g_date_time_ref (orage_event_get_date_end (event));
    while (g_date_time_compare (gdt_start, gdt_end) <= 0)
    {
        for (row = 0; row < 6; row++)
        {
            date_found = FALSE;
            for (col = 0; col < 7; col++)
            {
                cell = self->month_cell[row][col];

                if (orage_gdatetime_compare_date (
                    orage_month_cell_get_date (cell), gdt_start) == 0)
                {
                    date_found = TRUE;
                    orage_month_cell_set_highlight (cell, TRUE);
                    orage_month_cell_insert_event (cell, event);
                }
            }

            if (date_found)
                break;
        }

        next = g_date_time_add_days (gdt_start, 1);
        g_date_time_unref (gdt_start);

        gdt_start = next;
    }

    g_date_time_unref (gdt_start);
    g_date_time_unref (gdt_end);
}
