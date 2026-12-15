#ifndef BT_SIMPLEX_SOLVER_INTERFACE_H
#define BT_SIMPLEX_SOLVER_INTERFACE_H

#include "LinearMath/cbtVector3.h"

#define NO_VIRTUAL_INTERFACE 1
#ifdef NO_VIRTUAL_INTERFACE
#include "cbtVoronoiSimplexSolver.h"
#define cbtSimplexSolverInterface cbtVoronoiSimplexSolver
#else

/// cbtSimplexSolverInterface can incrementally calculate distance between origin and up to 4 vertices
/// Used by GJK or Linear Casting. Can be implemented by the Johnson-algorithm or alternative approaches based on
/// voronoi regions or barycentric coordinates
class cbtSimplexSolverInterface
{
public:
	virtual ~cbtSimplexSolverInterface(){};

	virtual void reset() = 0;

	virtual void addVertex(const cbtVector3& w, const cbtVector3& p, const cbtVector3& q) = 0;

	virtual bool closest(cbtVector3& v) = 0;

	virtual cbtScalar maxVertex() = 0;

	virtual bool fullSimplex() const = 0;

	virtual int getSimplex(cbtVector3* pBuf, cbtVector3* qBuf, cbtVector3* yBuf) const = 0;

	virtual bool inSimplex(const cbtVector3& w) = 0;

	virtual void backup_closest(cbtVector3& v) = 0;

	virtual bool emptySimplex() const = 0;

	virtual void compute_points(cbtVector3& p1, cbtVector3& p2) = 0;

	virtual int numVertices() const = 0;
};
#endif
#endif  //BT_SIMPLEX_SOLVER_INTERFACE_H
