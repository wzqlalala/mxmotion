#ifndef MOTION_FILEPS_H
#define MOTION_FILEPS_H

#include "motion/core/Stream.h"
//#include "motion/core/Matrix.h"
#include "motion/core/Vector.h"
#include "motion/core/Vector2.h"

namespace motion {

/// Class for RGB color for a PostScript
/// item (line, circle, etc)

class MotionApi MotionFile_ps_color {
  public:
    double r;
    double g;
    double b;

    MotionFile_ps_color() { r = g = b = 0; }
    MotionFile_ps_color(double mr, double mg, double mb) {
        r = mr;
        g = mg;
        b = mb;
    };

    void Set(double mr, double mg, double mb) {
        r = mr;
        g = mg;
        b = mb;
    };
    void SetGray(double mgr) {
        r = mgr;
        g = mgr;
        b = mgr;
    };

    static const MotionFile_ps_color WHITE;
    static const MotionFile_ps_color BLACK;
};

/// Class for settings of an axis (x or y, or t) of a 2D
/// plotting of a function on a EPS file.

class MotionApi MotionFile_ps_axis_setting {
  public:
    bool axis;
    MotionFile_ps_color axis_color;
    double axis_width;
    bool ticks;
    double ticks_step;
    double ticks_width;
    static const int PS_STRLEN_LABEL = 100;
    char label[PS_STRLEN_LABEL];
    MotionFile_ps_color label_color;
    double label_fontsize;
    int label_fontname;
    bool numbers;
    MotionFile_ps_color numbers_color;
    double numbers_fontsize;
    double min;
    double max;

    // Members:
    MotionFile_ps_axis_setting();

    void InitializeDefaults();
    bool SetLabel(char* ml) {
        if (strlen(ml) < PS_STRLEN_LABEL)
            strcpy(label, ml);
        else
            return false;
        return true;
    }
};

/// Class for generic settings of a 2D
/// plotting of a function on a EPS file.

class MotionApi MotionFile_ps_graph_setting {
  public:
    MotionFile_ps_axis_setting Xaxis;
    MotionFile_ps_axis_setting Yaxis;

    bool gridx;
    bool gridy;
    double grid_width;
    MotionFile_ps_color grid_color;
    static const int PS_STRLEN_TITLE = 100;
    char title[PS_STRLEN_TITLE];
    MotionFile_ps_color title_color;
    double title_fontsize;
    int title_fontname;

    double picture_sizeX;
    double picture_sizeY;

    MotionFile_ps_color def_line_color;
    double def_line_width;

    // Members:
    MotionFile_ps_graph_setting();
    MotionFile_ps_graph_setting(MotionFile_ps_graph_setting& source);

    void InitializeDefaults();
    bool SetTitle(char* ml) {
        if (strlen(ml) < PS_STRLEN_TITLE)
            strcpy(this->title, ml);
        else
            return false;
        return true;
    }
};

/// Class for postScript(TM) output.
/// Defines special file class MotionFile_ps for EPS
/// or PS output, i.e. Encapsulated PostScript or
/// PostScript (TM) files including vectorial plots,
/// graphs, lines, fonts, etc.

class MotionApi MotionFile_ps : public MotionStreamOutAsciiFile {
  protected:
    double unit_scale;     // (72)/(current length unit, in inches)
    MotionVector2<> page_size;  // max width/height, or initial w/h of bbox for eps

    // graph-viewport variables, for transformation 2d graph space <-> page space
    MotionVector2<> G_p;         // viewport position of left-lower corner, in page space
    MotionVector2<> Gs_p;        // viewport width/height, in page space
    MotionVector2<> Gc_g;        // viewport center, in world or graph space;
    MotionVector2<> Gz;          // viewport x,y zoom factors, as (page unit)/(2dgraph units)
    char prolog_file[150];  // path and name of Motion eps prolog file (default "prolog.ps")

  public:
    enum class Justification {
        LEFT,
        RIGHT,
        CENTER,
    };

    enum class Space {
        PAGE,
        GRAPH
    };

    static const double PS_SCALE_CENTIMETERS;
    static const double PS_SCALE_INCHES;

    //
    // CONSTRUCTORS
    //

    // MotionFile_ps(char m_name[]) : MotionStreamOutAsciiFile(m_name);
    /// Constructor, with optional position and size of bounding box
    MotionFile_ps(char* m_name,
              double x = 1,
              double y = 1,
              double w = 20,
              double h = 29,
              char* m_prolog_file = (char*)"prolog.ps");

    /// Destructor. Write trailer to PS file and close it.
    ~MotionFile_ps();

    //
    // FUNCTIONS
    //

    // Functions for setting the viewport of graphs for graph plotting

    /// Get viewport position of left-lower graph corner, in page space
    const MotionVector2<>& Get_G_p() const { return G_p; };
    /// Get viewport width/height of graph, in page space
    const MotionVector2<>& Get_Gs_p() const { return Gs_p; };
    /// Get viewport center, in 2d graph space;
    const MotionVector2<>& Get_Gc_g() const { return Gc_g; };
    /// Get viewport graph zoom factor:
    const MotionVector2<>& Get_Gz() const { return Gz; };
    /// Set viewport position of left-lower graph corner, in page space
    void Set_G_p(MotionVector2<> mv) { G_p = mv; };
    /// Set viewport width/height of graph, in page space
    void Set_Gs_p(MotionVector2<> mv) { Gs_p = mv; };
    /// Set viewport center, in 2d graph space;
    void Set_Gc_g(MotionVector2<> mv) { Gc_g = mv; };
    /// Set viewport graph zoom factor:
    void Set_Gz(double mz) {
        Gz.x() = mz;
        Gz.y() = mz;
    }
    /// Set viewport graph zoom factor:
    void Set_Gz(MotionVector2<> mz) { Gz = mz; }
    /// Set viewport zoom and pan (center) given the max/min
    /// extension in graph space
    void Set_ZoomPan_by_fit(double Xgmin, double Xgmax, double Ygmin, double Ygmax);

    /// Transform position from 'page space' to 'graph viewport space'
    MotionVector2<> To_page_from_graph(MotionVector2<> mv_g) const;
    /// Transform position from 'graph viewport space' to 'page space',
    MotionVector2<> To_graph_from_page(MotionVector2<> mv_p) const;

    MotionVector2<> TransPt(MotionVector2<> mfrom, Space space) const;

    // --- Functions which record graphical operations on file ------

    // Set graphical mode

    /// 设置 gray level of next drawn item, 0..1
    void SetGray(double mf);
    /// 设置 width of next drawn line
    void SetWidth(double mf);
    /// 设置 linecap
    void SetLinecap(double mf);
    /// 设置 RGB color of next drawn item
    void SetRGB(double r, double g, double b);
    /// 设置 color of next drawn item
    void SetRGB(MotionFile_ps_color mc) { SetRGB(mc.r, mc.g, mc.b); };
    /// 设置 font of next drawn text (note: must use
    /// PS embedded fonts like "Times-Roman", etc.)
    void SetFont(char* name, double size);

    // Low level draw functions

    void CustomPsCommand(char* command);
    void MoveTo(MotionVector2<> mp);  // move the cursor
    void StartLine();            // always sequence StartLine()..AddLinePoint()..PaintStroke()
    void AddLinePoint(MotionVector2<> mp);
    void CloseLine();
    void PaintStroke();  // after the line has been set, this draws it!
    void PaintFill();    // same as before, but fills the enclosed area.
    void Clip();         // same as before, but defines clip region.
    void GrSave();       // save graph variable status (current clip region, linewidth, colors, etc.)
    void GrRestore();    // restore graph variable status (current clip region, linewidth, colors, etc.)

    // Hi level draw functions: if space = PS_SPACE_GRAPH the coords are considered in 2d
    // graph space and then projected and clipped onto it, otherwise are in page space.

    /// Draws a single "dot" point,
    void DrawPoint(MotionVector2<> mfrom, Space space);
    /// Draws line from point to point,
    void DrawLine(MotionVector2<> mfrom, MotionVector2<> mto, Space space);
    /// Draws rectangle from point to point
    void DrawRectangle(MotionVector2<> mfrom, MotionVector2<> mwh, Space space, bool filled);
    /// Sets clip rectangle draw region, from point to point (remember GrSave() and GrRestore() before and later..)
    void ClipRectangle(MotionVector2<> mfrom, MotionVector2<> mwh, Space space);
    /// Sets clip rectangle as graph region (remember GrSave() and GrRestore() before and later..)
    void ClipToGraph();

    /// Draw text at given position
    void DrawText(MotionVector2<> mfrom, char* string, Space space, Justification justified = Justification::LEFT);
    /// Draw number at given position
    void DrawText(MotionVector2<> mfrom, double number, Space space, Justification justified = Justification::LEFT);

    /// Draw the x/y axes for the graph viewport
    void DrawGraphAxes(MotionFile_ps_graph_setting* msetting);

    /// Draw a line into graph viewport, where the xy coords are stored in two
    /// separate arrays:
    void DrawGraphXY(const MotionArray<>& Yvalues, const MotionArray<>& Xvalues);

    /// Draw a line into graph viewport, where the y coords are into an array
    /// and x coords run form Xfrom... with steps Xsteps-
    void DrawGraphXY(const MotionArray<>& Yvalues, double Xfrom, double Xstep);

    /// Draws a text label (with "fontsize" size) with potion relative to low-left corner
    /// of graph. If "dolinesample= true", also draws a little horizontal sample of line
    /// with current width/color on the left of the label.
    void DrawGraphLabel(double dx,
                        double dy,
                        double fontsize,
                        char* label,
                        int dolinesample,
                        bool background = true,
                        double backwidth = 3.0,
                        MotionFile_ps_color bkgndcolor = MotionFile_ps_color::WHITE);
};

extern MotionApi MotionVector2<> pv_set(double x, double y);
extern MotionApi MotionVector2<> pv_set(MotionVector<> mv);


}  // end namespace motion

#endif
