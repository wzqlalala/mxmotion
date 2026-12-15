#ifndef MOTION_PROFILER_H
#define MOTION_PROFILER_H

//To disable built-in profiling, please comment out next line
//#define MOTION_NO_PROFILE 1

#ifndef MOTION_NO_PROFILE

#include <cstdio>
#include <new>
#include <cfloat>
#include <cfloat>
#include <ctime>
#include <ratio>
#include <chrono>
#include "motion/core/ApiCE.h"

namespace motion {
namespace utils {



///A node in the Profile Hierarchy Tree
class  MotionApi MotionProfileNode {

public:
	MotionProfileNode( const char * name, MotionProfileNode * parent );
	~MotionProfileNode( void );

	MotionProfileNode * Get_Sub_Node( const char * name );

	MotionProfileNode * Get_Parent( void )		{ return Parent; }
	MotionProfileNode * Get_Sibling( void )		{ return Sibling; }
	MotionProfileNode * Get_Child( void )			{ return Child; }

	void				CleanupMemory();
	void				Reset( void );
	void				Call( void );
	bool				Return( void );

	const char *	Get_Name( void )				{ return Name; }
	int				Get_Total_Calls( void )		{ return TotalCalls; }
	float				Get_Total_Time( void )		{ return TotalTime; }

protected:

	const char *	Name;
	int				TotalCalls;
	float				TotalTime;
	unsigned long int			StartTime;
	int				RecursionCounter;

	MotionProfileNode *	Parent;
	MotionProfileNode *	Child;
	MotionProfileNode *	Sibling;
};

///An iterator to navigate through the tree
class  MotionApi  MotionProfileIterator
{
public:
	// Access all the children of the current parent
	void				First(void);
	void				Next(void);
	bool				Is_Done(void);
	bool                Is_Root(void) { return (CurrentParent->Get_Parent() == 0); }

	void				Enter_Child( int index );		// Make the given child the new parent
	void				Enter_Largest_Child( void );	// Make the largest child the new parent
	void				Enter_Parent( void );			// Make the current parent's parent the new parent

	// Access the current child
	const char *	Get_Current_Name( void )			{ return CurrentChild->Get_Name(); }
	int				Get_Current_Total_Calls( void )	{ return CurrentChild->Get_Total_Calls(); }
	float				Get_Current_Total_Time( void )	{ return CurrentChild->Get_Total_Time(); }

	// Access the current parent
	const char *	Get_Current_Parent_Name( void )			{ return CurrentParent->Get_Name(); }
	int				Get_Current_Parent_Total_Calls( void )	{ return CurrentParent->Get_Total_Calls(); }
	float				Get_Current_Parent_Total_Time( void )	{ return CurrentParent->Get_Total_Time(); }

protected:

	MotionProfileNode *	CurrentParent;
	MotionProfileNode *	CurrentChild;

	MotionProfileIterator( MotionProfileNode * start );
	friend	class		MotionProfileManager;
};


///The Manager for the Profile system
class  MotionApi MotionProfileManager {
public:
	static	void						Start_Profile( const char * name );
	static	void						Stop_Profile( void );

	static	void						CleanupMemory(void)
	{
		Root.CleanupMemory();
	}

	static	void						Reset( void );
	static	void						Increment_Frame_Counter( void );
	static	int						Get_Frame_Count_Since_Reset( void )		{ return FrameCounter; }
	static	float						Get_Time_Since_Reset( void );

	static	MotionProfileIterator *	Get_Iterator( void )	
	{ 
		
		return new MotionProfileIterator( &Root ); 
	}
	static	void						Release_Iterator( MotionProfileIterator * iterator ) { delete ( iterator); }

	static void	dumpRecursive(MotionProfileIterator* profileIterator, int spacing);

	static void	dumpAll();

private:
	static	MotionProfileNode			Root;
	static	MotionProfileNode *			CurrentNode;
	static	int						FrameCounter;
	static	unsigned long int					ResetTime;
};


///ProfileSampleClass is a simple way to profile a function's scope
///Use the BT_PROFILE macro at the start of scope to time
class  MotionApi  CProfileSample {
public:
	CProfileSample( const char * name )
	{ 
		MotionProfileManager::Start_Profile( name ); 
	}

	~CProfileSample( void )					
	{ 
		MotionProfileManager::Stop_Profile(); 
	}
};



}  // end namespace utils
}  // end namespace motion


#define	MOTION_PROFILE( name )			motion::utils::CProfileSample __ch_profile( name )

#else

#define	MOTION_PROFILE( name )

#endif //#ifndef MOTION_NO_PROFILE



#endif //QUICK_PROF_H


