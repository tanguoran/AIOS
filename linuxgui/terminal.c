// Trusted VTE frontend. The shell has no display-owner channel. The only
// control input from AIOS is a bounded tuple of appearance preferences.
#include <gtk/gtk.h>
#include <vte/vte.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static VteTerminal *term;
static int zoom, points=13;
static const char *palette[][4]={
    {"#101928","#e1eaf7","#72e5ce","#33496a"},
    {"#f8f7f2","#172337","#1469ad","#cbdffb"},
    {"#10241f","#def4e5","#e4cb81","#365851"},
    {"#002b36","#b5cbcc","#f6c45c","#155062"}
};

static void font(void) {
    PangoFontDescription *f=pango_font_description_from_string("DejaVu Sans Mono");
    pango_font_description_set_size(f,CLAMP(points+zoom,9,32)*PANGO_SCALE);
    vte_terminal_set_font(term,f);
    pango_font_description_free(f);
}
static void style(void) {
    int theme=0,size=13,cursor=0;
    FILE *in=fopen("/run/app/appearance","re");
    if (in) {
        int n=fscanf(in,"%d %d %d",&theme,&size,&cursor);
        fclose(in);
        if (n!=3 || (unsigned)theme>=G_N_ELEMENTS(palette) || size<10 || size>28 || (unsigned)cursor>2) return;
    }
    GdkRGBA c[4];
    for (int i=0;i<4;i++) gdk_rgba_parse(&c[i],palette[theme][i]);
    vte_terminal_set_colors(term,&c[1],&c[0],NULL,0);
    vte_terminal_set_color_cursor(term,&c[2]);
    vte_terminal_set_color_highlight(term,&c[3]);
    vte_terminal_set_cursor_shape(term,cursor==1 ? VTE_CURSOR_SHAPE_IBEAM :
                                       cursor==2 ? VTE_CURSOR_SHAPE_UNDERLINE : VTE_CURSOR_SHAPE_BLOCK);
    zoom=0;points=size;font();
}
static void changed(GFileMonitor *monitor,GFile *file,GFile *other,GFileMonitorEvent event,gpointer data) {
    (void)monitor;(void)file;(void)other;(void)event;(void)data;
    style();
}
static gboolean keys(GtkWidget *w,GdkEventKey *e,gpointer data) {
    (void)w;(void)data;
    if (!(e->state&GDK_CONTROL_MASK) || (e->state&GDK_MOD1_MASK)) return FALSE;
    guint key=gdk_keyval_to_lower(e->keyval);
    if ((e->state&GDK_SHIFT_MASK) && key==GDK_KEY_c)
        vte_terminal_copy_clipboard_format(term,VTE_FORMAT_TEXT);
    else if ((e->state&GDK_SHIFT_MASK) && key==GDK_KEY_v)
        vte_terminal_paste_clipboard(term);
    else {
        if (key==GDK_KEY_plus || key==GDK_KEY_equal || key==GDK_KEY_KP_Add) zoom++;
        else if (key==GDK_KEY_minus || key==GDK_KEY_KP_Subtract) zoom--;
        else if (key==GDK_KEY_0) zoom=0;
        else return FALSE;
        zoom=CLAMP(zoom,9-points,32-points);font();
    }
    return TRUE;
}
static int status;
static void spawned(VteTerminal *terminal,GPid child,GError *error,gpointer user) {
    (void)terminal;(void)user;
    if (error || child<0) {status=1;gtk_main_quit();}
}
int main(int argc,char **argv) {
    gtk_init(&argc,&argv);
    GtkWidget *window=gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window),"Terminal");
    gtk_window_set_decorated(GTK_WINDOW(window),FALSE);
    gtk_window_set_default_size(GTK_WINDOW(window),820,505);
    term=VTE_TERMINAL(vte_terminal_new());
    vte_terminal_set_scrollback_lines(term,5000);
    vte_terminal_set_scroll_on_keystroke(term,TRUE);
    vte_terminal_set_allow_hyperlink(term,FALSE);
    vte_terminal_set_mouse_autohide(term,TRUE);
    GtkCssProvider *provider=gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider,"vte-terminal { padding: 12px 15px; }",-1,NULL);
    gtk_style_context_add_provider(gtk_widget_get_style_context(GTK_WIDGET(term)),
                                   GTK_STYLE_PROVIDER(provider),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
    gtk_container_add(GTK_CONTAINER(window),GTK_WIDGET(term));
    g_signal_connect(term,"key-press-event",G_CALLBACK(keys),NULL);
    g_signal_connect_swapped(term,"child-exited",G_CALLBACK(gtk_main_quit),NULL);
    g_signal_connect_swapped(window,"destroy",G_CALLBACK(gtk_main_quit),NULL);
    GFile *file=g_file_new_for_path("/run/app/appearance");
    GFileMonitor *monitor=g_file_monitor_file(file,G_FILE_MONITOR_NONE,NULL,NULL);
    g_object_unref(file);
    if (monitor) g_signal_connect(monitor,"changed",G_CALLBACK(changed),NULL);
    style();
    gtk_widget_show_all(window);
    gtk_widget_grab_focus(GTK_WIDGET(term));
    char *shell[]={"/usr/bin/bash","--noprofile","--norc","-i",NULL};
    // The compatibility image ships en_US.utf8 but no C.utf8. Keep byte
    // ordering while allowing Bash and ls to handle UTF-8 home entries.
    char *env[]={"TERM=xterm-256color","COLORTERM=truecolor","LANG=en_US.UTF-8","LC_COLLATE=C",
                 "SHELL=/usr/bin/bash","HISTFILE=/dev/null",
                 "PS1=\\[\\e[1;36m\\]aios\\[\\e[0m\\] \\w \\$ ",NULL};
    vte_terminal_spawn_async(term,VTE_PTY_NO_HELPER,"/home/app",shell,env,G_SPAWN_DEFAULT,
                             NULL,NULL,NULL,10000,NULL,spawned,NULL);
    gtk_main();
    if (monitor) g_object_unref(monitor);
    return status;
}
