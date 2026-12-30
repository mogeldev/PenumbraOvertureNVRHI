/*
 * Copyright (C) 2006-2010 - Frictional Games
 *
 * This file is part of HPL1 Engine.
 *
 * HPL1 Engine is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * HPL1 Engine is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with HPL1 Engine.  If not, see <http://www.gnu.org/licenses/>.
 */
#include "Implementation/VertexBufferVBO.h"
#include "System/LowLevelSystem.h"
#include "Math/Math.h"
#include "Graphics/LowLevelGraphics.h"

#include <memory.h>

#include <GL/GLee.h>


namespace hpl {

#define BUFFER_OFFSET(i) ((void*)(i*sizeof(float)))

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cVertexBufferVBO::cVertexBufferVBO(iLowLevelGraphics* apLowLevelGraphics,tVertexFlag aFlags,
		eVertexBufferDrawType aDrawType,eVertexBufferUsageType aUsageType,
		int alReserveVtxSize,int alReserveIdxSize) :
	iVertexBufferData(apLowLevelGraphics, aFlags, aDrawType,aUsageType, alReserveVtxSize, alReserveIdxSize)
	{
		for(int i=0;i< klNumOfVertexFlags; i++)
			mvArrayHandle[i] = 0;

		mlElementHandle =0;
	}

	cVertexBufferVBO::~cVertexBufferVBO()
	{
		for(int i=0;i< klNumOfVertexFlags; i++)
		{
			mvVertexArray[i].clear();
			if(mVertexFlags & kvVertexFlags[i])
			{
				glDeleteBuffersARB(1,(GLuint *)&mvArrayHandle[i]);
			}
		}

		mvIndexArray.clear();

		glDeleteBuffersARB(1,(GLuint *)&mlElementHandle);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cVertexBufferVBO::CreateGpuData()
	{
		GLenum usageType = GL_STATIC_DRAW_ARB;
		if(mUsageType== eVertexBufferUsageType_Dynamic) usageType = GL_DYNAMIC_DRAW_ARB;
		else if(mUsageType== eVertexBufferUsageType_Stream) usageType = GL_STREAM_DRAW_ARB;

		//Create the VBO vertex arrays
		for(int i=0;i< klNumOfVertexFlags; i++)
		{
			if(mVertexFlags & kvVertexFlags[i])
			{
				glGenBuffersARB(1,(GLuint *)&mvArrayHandle[i]);
				glBindBufferARB(GL_ARRAY_BUFFER_ARB, mvArrayHandle[i]);

				glBufferDataARB(GL_ARRAY_BUFFER_ARB, mvVertexArray[i].size()*sizeof(float),
						&(mvVertexArray[i][0]), usageType);

				glBindBufferARB(GL_ARRAY_BUFFER_ARB, 0);

				//Log("%d-Handle: %d, size: %d \n",i,mvArrayHandle[i], mvVertexArray);
			}
		}

		//Create the VBO index array
		glGenBuffersARB(1,(GLuint *)&mlElementHandle);
		glBindBufferARB(GL_ELEMENT_ARRAY_BUFFER_ARB,mlElementHandle);
		glBufferDataARB(GL_ELEMENT_ARRAY_BUFFER_ARB, GetIndexNum()*sizeof(unsigned int),
														&mvIndexArray[0], usageType);
		glBindBufferARB(GL_ELEMENT_ARRAY_BUFFER_ARB,0);
	}

	//-----------------------------------------------------------------------

	iVertexBufferData* cVertexBufferVBO::CreateEmptyCopy(eVertexBufferUsageType aUsageType,
														int alReserveVtxSize, int alReserveIdxSize)
	{
		return hplNew( cVertexBufferVBO, (mpLowLevelGraphics, mVertexFlags,mDrawType,aUsageType,
											alReserveVtxSize,alReserveIdxSize) );
	}

	//-----------------------------------------------------------------------

	void cVertexBufferVBO::UpdateData(tVertexFlag aTypes, bool abIndices)
	{
		GLenum usageType = GL_STATIC_DRAW_ARB;
		if(mUsageType== eVertexBufferUsageType_Dynamic) usageType = GL_DYNAMIC_DRAW_ARB;
		else if(mUsageType== eVertexBufferUsageType_Stream) usageType = GL_STREAM_DRAW_ARB;

		//Create the VBO vertex arrays
		for(int i=0;i< klNumOfVertexFlags; i++)
		{
			if((mVertexFlags & kvVertexFlags[i]) && (aTypes & kvVertexFlags[i]))
			{
				glBindBufferARB(GL_ARRAY_BUFFER_ARB, mvArrayHandle[i]);

				//This was apparently VERY slow.
				glBufferDataARB(GL_ARRAY_BUFFER_ARB, mvVertexArray[i].size()*sizeof(float),
					NULL, usageType);//Clear memory

				glBufferDataARB(GL_ARRAY_BUFFER_ARB, mvVertexArray[i].size()*sizeof(float),
					&(mvVertexArray[i][0]), usageType);
			}
		}
		glBindBufferARB(GL_ARRAY_BUFFER_ARB, 0);

		//Create the VBO index array
		if(abIndices)
		{
			glBindBufferARB(GL_ELEMENT_ARRAY_BUFFER_ARB,mlElementHandle);

			//glBufferDataARB(GL_ELEMENT_ARRAY_BUFFER_ARB,GetIndexNum()*sizeof(unsigned int),
			//	NULL, usageType);

			glBufferDataARB(GL_ELEMENT_ARRAY_BUFFER_ARB, GetIndexNum()*sizeof(unsigned int),
				&mvIndexArray[0], usageType);

			glBindBufferARB(GL_ELEMENT_ARRAY_BUFFER_ARB,0);
		}
	}

	//-----------------------------------------------------------------------

	void cVertexBufferVBO::Draw(eVertexBufferDrawType aDrawType)
	{
		eVertexBufferDrawType drawType = aDrawType == eVertexBufferDrawType_LastEnum ? mDrawType : aDrawType;

		///////////////////////////////
		//Get the draw type
		GLenum mode = GL_TRIANGLES;
		if(drawType==eVertexBufferDrawType_Quad)		mode = GL_QUADS;
		else if(drawType==eVertexBufferDrawType_Lines)	mode = GL_LINE_STRIP;

		//////////////////////////////////
		//Bind and draw the buffer
		int lSize = mlElementNum;
		if(mlElementNum<0) lSize = GetIndexNum();

		glBindBufferARB(GL_ELEMENT_ARRAY_BUFFER_ARB,mlElementHandle);

		glDrawElements(mode,lSize,GL_UNSIGNED_INT, (char*) NULL);
		mpLowLevelGraphics->GetStats()->AddDraw(mode==GL_TRIANGLES ? lSize/3 : mode==GL_QUADS ? lSize/2 : 0);

		glBindBufferARB(GL_ELEMENT_ARRAY_BUFFER_ARB,0);
	}

	//-----------------------------------------------------------------------

	void cVertexBufferVBO::DrawIndices(unsigned int *apIndices, int alCount,eVertexBufferDrawType aDrawType)
	{
		eVertexBufferDrawType drawType = aDrawType == eVertexBufferDrawType_LastEnum ? mDrawType : aDrawType;

		///////////////////////////////
		//Get the draw type
		GLenum mode = GL_TRIANGLES;
		if(drawType==eVertexBufferDrawType_Quad)		mode = GL_QUADS;
		else if(drawType==eVertexBufferDrawType_Lines)	mode = GL_LINE_STRIP;

		//////////////////////////////////
		//Bind and draw the buffer
		glDrawElements(mode, alCount, GL_UNSIGNED_INT, apIndices);
		mpLowLevelGraphics->GetStats()->AddDraw(mode==GL_TRIANGLES ? alCount/3 : mode==GL_QUADS ? alCount/2 : 0);
	}


	//-----------------------------------------------------------------------

	void cVertexBufferVBO::Bind()
	{
		SetVertexStates(mVertexFlags);
	}

	//-----------------------------------------------------------------------

	void cVertexBufferVBO::UnBind()
	{
		glBindBufferARB(GL_ARRAY_BUFFER_ARB,0);
	}

	//-----------------------------------------------------------------------


	/////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	/////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	int cVertexBufferVBO::GetElementNum(tVertexFlag aFlag)
	{
		int idx = cMath::Log2ToInt((int)aFlag);

		return kvVertexElements[idx];
	}
	//-----------------------------------------------------------------------

	void cVertexBufferVBO::SetVertexStates(tVertexFlag aFlags)
	{
		/// COLOR 0 /////////////////////////
		if(aFlags & eVertexFlag_Color0)
		{
			glEnableClientState(GL_COLOR_ARRAY );

			int idx = cMath::Log2ToInt(eVertexFlag_Color0);
			glBindBufferARB(GL_ARRAY_BUFFER_ARB,mvArrayHandle[idx]);
			glColorPointer(kvVertexElements[idx],GL_FLOAT, 0, (char*)NULL);
		}
		else
		{
			glDisableClientState(GL_COLOR_ARRAY );
		}

		/// NORMAL /////////////////////////
		if(aFlags & eVertexFlag_Normal)
		{
			glEnableClientState(GL_NORMAL_ARRAY );

			int idx = cMath::Log2ToInt(eVertexFlag_Normal);
			glBindBufferARB(GL_ARRAY_BUFFER_ARB,mvArrayHandle[idx]);
			glNormalPointer(GL_FLOAT, 0, (char*)NULL);
		}
		else
		{
			glDisableClientState(GL_NORMAL_ARRAY );
		}

		/// TEXTURE 0 /////////////////////////
		if(aFlags & eVertexFlag_Texture0)
		{
			glClientActiveTexture(GL_TEXTURE0_ARB);
			glEnableClientState(GL_TEXTURE_COORD_ARRAY );

			int idx =  cMath::Log2ToInt(eVertexFlag_Texture0);
			glBindBufferARB(GL_ARRAY_BUFFER_ARB,mvArrayHandle[idx]);
			glTexCoordPointer(kvVertexElements[idx],GL_FLOAT,0,(char*)NULL );
		}
		else {
			glClientActiveTexture(GL_TEXTURE0_ARB);
			glDisableClientState(GL_TEXTURE_COORD_ARRAY );
		}

		/// TEXTURE 1 /////////////////////////
		if(aFlags & eVertexFlag_Texture1){
			glClientActiveTexture(GL_TEXTURE1_ARB);
			glEnableClientState(GL_TEXTURE_COORD_ARRAY );

			int idx =  cMath::Log2ToInt(eVertexFlag_Texture1);
			glBindBufferARB(GL_ARRAY_BUFFER_ARB,mvArrayHandle[idx]);

			if(mbTangents)
				glTexCoordPointer(4,GL_FLOAT,0,(char*)NULL );
			else
				glTexCoordPointer(kvVertexElements[idx],GL_FLOAT,0,(char*)NULL );
		}
		else {
			glClientActiveTexture(GL_TEXTURE1_ARB);
			glDisableClientState(GL_TEXTURE_COORD_ARRAY );
		}

		/// TEXTURE 2 /////////////////////////
		if(aFlags & eVertexFlag_Texture2){
			glClientActiveTexture(GL_TEXTURE2_ARB);
			glEnableClientState(GL_TEXTURE_COORD_ARRAY );

			int idx =  cMath::Log2ToInt(eVertexFlag_Texture2);
			glBindBufferARB(GL_ARRAY_BUFFER_ARB,mvArrayHandle[idx]);
			glTexCoordPointer(kvVertexElements[idx],GL_FLOAT,0,(char*)NULL );
		}
		else {
			glClientActiveTexture(GL_TEXTURE2_ARB);
			glDisableClientState(GL_TEXTURE_COORD_ARRAY );
		}

		/// TEXTURE 3 /////////////////////////
		if(aFlags & eVertexFlag_Texture3){
			glClientActiveTexture(GL_TEXTURE3_ARB);
			glEnableClientState(GL_TEXTURE_COORD_ARRAY );

			int idx =  cMath::Log2ToInt(eVertexFlag_Texture3);
			glBindBufferARB(GL_ARRAY_BUFFER_ARB,mvArrayHandle[idx]);
			glTexCoordPointer(kvVertexElements[idx],GL_FLOAT,0,(char*)NULL );
		}
		else {
			glClientActiveTexture(GL_TEXTURE3_ARB);
			glDisableClientState(GL_TEXTURE_COORD_ARRAY );
		}

		/// TEXTURE 4 /////////////////////////
		if(aFlags & eVertexFlag_Texture4){
			glClientActiveTexture(GL_TEXTURE4_ARB);
			glEnableClientState(GL_TEXTURE_COORD_ARRAY );

			int idx =  cMath::Log2ToInt(eVertexFlag_Texture4);
			glBindBufferARB(GL_ARRAY_BUFFER_ARB,mvArrayHandle[idx]);
			glTexCoordPointer(kvVertexElements[idx],GL_FLOAT,0,(char*)NULL );
		}
		else {
			glClientActiveTexture(GL_TEXTURE4_ARB);
			glDisableClientState(GL_TEXTURE_COORD_ARRAY );
		}

		/// POSITION /////////////////////////
		if(aFlags & eVertexFlag_Position){
			glEnableClientState(GL_VERTEX_ARRAY );

			int idx = cMath::Log2ToInt(eVertexFlag_Position);
			glBindBufferARB(GL_ARRAY_BUFFER_ARB,mvArrayHandle[idx]);
			glVertexPointer(kvVertexElements[idx],GL_FLOAT, 0, (char*)NULL);
		}
		else
		{
			glDisableClientState(GL_VERTEX_ARRAY );
		}

		glBindBufferARB(GL_ARRAY_BUFFER_ARB,0);
	}

	//-----------------------------------------------------------------------

}

//Old code for compiling all to one array.
//Log("Compiling VBO..\n");

/*int lNum = 0;
int lSize = 0;
int lNumSize = 0;
//Deterimine the number of arrays and the size.
Log("calc size: ");
for(int i=0;i< klNumOfVertexFlags; i++)
{
if(mVertexFlags & kvVertexFlags[i]){
lNum++;

//if(lSize != -1 && lSize != mvTempVertexArray[i].size()){
//	return false;
//}

lSize += (int)mvTempVertexArray[i].size();

lNumSize = (int)mvTempVertexArray[i].size()/GetElementNum(kvVertexFlags[i]);

Log(" %d (%d * %d),",lSize,lNumSize, GetElementNum(kvVertexFlags[i]));
}
}
Log("\n");

//Get memory for the main array
mvVertexArray.resize(lSize);

//Copy the temp arrays into the main one
int lPos =0;

Log("Copy: \n");
for(int i=0;i< klNumOfVertexFlags; i++)
{
if(mVertexFlags & kvVertexFlags[i])
{
int lArraySize = (int)mvTempVertexArray[i].size();

Log(" %d (%d) -> %d \n",i,lArraySize,lPos );

memcpy(&mvVertexArray[lPos], &(mvTempVertexArray[i][0]), sizeof(float)*lArraySize);

mvArrayOffset[i] = lPos;

lPos += lArraySize;
mvTempVertexArray[i].clear();
}
}

Log("Array:\n");
for(int i=0;i< klNumOfVertexFlags; i++)
{
if(mVertexFlags & kvVertexFlags[i])
{
int lOffset =  mvArrayOffset[i];
int lElemNum = GetElementNum(kvVertexFlags[i]);

for(int j=0;j<lNumSize;j++)
{
Log("(");

for(int k=0;k<lElemNum;k++)
{
Log(" %.1f,",mvVertexArray[lOffset + j*lElemNum + k]);
}

Log(") ");
}

Log("\n");
}
}*/



