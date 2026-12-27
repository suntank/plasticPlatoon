/*
 * Copyright (C) 1997-2001 Id Software, Inc.
 * Copyright (C) 2016-2017 Daniel Gibson
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or (at
 * your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA
 * 02111-1307, USA.
 *
 * =======================================================================
 *
 * Mesh handling
 *
 * =======================================================================
 */

#include "header/local.h"

#include "header/DG_dynarr.h"

#define NUMVERTEXNORMALS 162
#define SHADEDOT_QUANT 16

static float r_avertexnormals[NUMVERTEXNORMALS][3] = {
#include "../constants/anorms.h"
};

/* precalculated dot products for quantized angles */
static float r_avertexnormal_dots[SHADEDOT_QUANT][256] = {
#include "../constants/anormtab.h"
};

typedef float vec4_t[4];
static vec4_t s_lerped[MAX_VERTS];
extern vec3_t lightspot;

typedef struct gl3_shadowinfo_s {
	vec3_t    lightspot;
	vec3_t    shadevector;
	dmdl_t*   paliashdr;
	entity_t* entity;
	const gl3model_t *model; /* view-selected mesh; entity retains canonical model */
} gl3_shadowinfo_t;

DA_TYPEDEF(gl3_shadowinfo_t, ShadowInfoArray_t);
// collect all models casting shadows (each frame)
// to draw shadows last
static ShadowInfoArray_t shadowModels = {0};

DA_TYPEDEF(gl3_alias_vtx_t, AliasVtxArray_t);
DA_TYPEDEF(GLushort, UShortArray_t);
// dynamic arrays to batch all the data of a model, so we can render a model in one draw call
static AliasVtxArray_t vtxBuf = {0};
static UShortArray_t idxBuf = {0};

void
GL3_ShutdownMeshes(void)
{
	da_free(vtxBuf);
	da_free(idxBuf);

	da_free(shadowModels);
}

static void
LerpVerts(qboolean powerUpEffect, int nverts, dtrivertx_t *v, dtrivertx_t *ov,
		dtrivertx_t *verts, float *lerp, float move[3],
		float frontv[3], float backv[3])
{
	int i;

	if (powerUpEffect)
	{
		for (i = 0; i < nverts; i++, v++, ov++, lerp += 4)
		{
			float *normal = r_avertexnormals[verts[i].lightnormalindex];

			lerp[0] = move[0] + ov->v[0] * backv[0] + v->v[0] * frontv[0] +
					  normal[0] * POWERSUIT_SCALE;
			lerp[1] = move[1] + ov->v[1] * backv[1] + v->v[1] * frontv[1] +
					  normal[1] * POWERSUIT_SCALE;
			lerp[2] = move[2] + ov->v[2] * backv[2] + v->v[2] * frontv[2] +
					  normal[2] * POWERSUIT_SCALE;
		}
	}
	else
	{
		for (i = 0; i < nverts; i++, v++, ov++, lerp += 4)
		{
			lerp[0] = move[0] + ov->v[0] * backv[0] + v->v[0] * frontv[0];
			lerp[1] = move[1] + ov->v[1] * backv[1] + v->v[1] * frontv[1];
			lerp[2] = move[2] + ov->v[2] * backv[2] + v->v[2] * frontv[2];
		}
	}
}


void
GL3_CreateAliasBuffers(gl3model_t *model)
{
	model->aliascache = Mod_BuildAliasCache(model->extradata);
	if (!model->aliascache) return;
	const pp_alias_topology_t *mesh = model->aliascache->topology;
	GL3_BindVAO(gl3state.vaoAlias);
	glGenBuffers(1, &model->alias_ebo);
	GL3_BindEBO(model->alias_ebo);
	unsigned index_count;
	unsigned short *indices = Mod_BuildPickupIndices(model->aliascache, model->name, &index_count, false);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, index_count * sizeof(GLushort), indices ? indices : mesh->indices, GL_STATIC_DRAW);
	free(indices);
	pp_static_index_total += index_count * sizeof(GLushort);
	glGenBuffers(1, &model->alias_uv_vbo);
	GL3_BindVBO(model->alias_uv_vbo);
	glBufferData(GL_ARRAY_BUFFER, mesh->num_vertices * 2 * sizeof(float), mesh->uv, GL_STATIC_DRAW);
	pp_static_vertex_total += mesh->num_vertices * 2 * sizeof(float);
	if (model->aliascache->static_xyz)
	{
		glGenBuffers(1, &model->alias_xyz_vbo);
		GL3_BindVBO(model->alias_xyz_vbo);
		glBufferData(GL_ARRAY_BUFFER, mesh->num_vertices * 3 * sizeof(float), model->aliascache->static_xyz, GL_STATIC_DRAW);
		pp_static_vertex_total += mesh->num_vertices * 3 * sizeof(float);
	}
	GL3_BindVBO(gl3state.vboAlias);
	GL3_BindEBO(gl3state.eboAlias);
	if (glGetError() != GL_NO_ERROR)
	{
		Com_Printf("%s: GPU allocation failed; using streaming fallback\n", model->name);
		GL3_FreeAliasBuffers(model);
	}
}

void
GL3_FreeAliasBuffers(gl3model_t *model)
{
	/* Deleting the currently bound name also changes GL's binding state. */
	GL3_BindVAO(gl3state.vaoAlias);
	GL3_BindVBO(gl3state.vboAlias);
	GL3_BindEBO(gl3state.eboAlias);
	glDeleteBuffers(1, &model->alias_ebo);
	glDeleteBuffers(1, &model->alias_uv_vbo);
	glDeleteBuffers(1, &model->alias_xyz_vbo);
	Mod_FreeAliasCache(model->aliascache);
	model->aliascache = NULL;
	model->alias_ebo = model->alias_uv_vbo = model->alias_xyz_vbo = 0;
}

/* Dynamic color remains instance-specific. Static position/UV/index data is shared. */
static void
DrawAliasCached(const gl3model_t *model, const entity_t *entity, const dtrivertx_t *verts,
	const float *shadedots, const vec3_t shadelight, float alpha,
	qboolean color_only, qboolean static_pose, double prep_started)
{
	const pp_alias_topology_t *mesh = model->aliascache->topology;
	da_clear(vtxBuf);
	gl3_alias_vtx_t *buf = da_addn_uninit(vtxBuf, mesh->num_vertices);
	float *colors = (float *)buf;
	for (unsigned i = 0; i < mesh->num_vertices; ++i)
	{
		unsigned source = mesh->source[i];
		float brightness = color_only ? 1.0f : shadedots[verts[source].lightnormalindex];
		float *color = static_pose ? colors+i*4 : buf[i].color;
		if (!static_pose) VectorCopy(s_lerped[source], buf[i].pos);
		for (int j = 0; j < 3; ++j) color[j] = brightness * shadelight[j];
		color[3] = alpha;
	}
	PP_PERF(model_ms, PP_PerfNow()-prep_started);
	GL3_BindVAO(gl3state.vaoAlias);
	GL3_BindVBO(gl3state.vboAlias);
	size_t bytes = mesh->num_vertices * (static_pose ? 4*sizeof(float) : sizeof(*buf));
	glBufferData(GL_ARRAY_BUFFER, bytes, buf, GL_STREAM_DRAW);
	PP_PERF(dynamic_vertex_bytes, bytes);
	qglVertexAttribPointer(GL3_ATTRIB_COLOR, 4, GL_FLOAT, GL_FALSE,
		static_pose ? 4*sizeof(float) : sizeof(*buf), static_pose ? 0 : offsetof(gl3_alias_vtx_t, color));
	if (static_pose) GL3_BindVBO(model->alias_xyz_vbo);
	qglVertexAttribPointer(GL3_ATTRIB_POSITION, 3, GL_FLOAT, GL_FALSE,
		static_pose ? 3*sizeof(float) : sizeof(*buf), 0);
	GL3_BindVBO(model->alias_uv_vbo);
	qglVertexAttribPointer(GL3_ATTRIB_TEXCOORD, 2, GL_FLOAT, GL_FALSE, 2*sizeof(float), 0);
	GL3_BindEBO(model->alias_ebo);
	pp_alias_range_t range = {0, mesh->num_indices};
	if (static_pose && r_cull->value)
		range = Mod_PickupIndexRange(model->aliascache, entity, r_newrefdef.vieworg, false);
	PP_DrawElements(GL_TRIANGLES, range.count, GL_UNSIGNED_SHORT, (const void *)((size_t)range.first * sizeof(GLushort)));
	PP_RENDER_COUNT(model_triangles, range.count/3);
	/* Shadow and fallback paths use the original interleaved layout. */
	GL3_BindVBO(gl3state.vboAlias);
	qglVertexAttribPointer(GL3_ATTRIB_POSITION, 3, GL_FLOAT, GL_FALSE, sizeof(*buf), 0);
	qglVertexAttribPointer(GL3_ATTRIB_TEXCOORD, 2, GL_FLOAT, GL_FALSE, sizeof(*buf), offsetof(gl3_alias_vtx_t, texCoord));
	qglVertexAttribPointer(GL3_ATTRIB_COLOR, 4, GL_FLOAT, GL_FALSE, sizeof(*buf), offsetof(gl3_alias_vtx_t, color));
}

/* A figure alone in a frame (Your soldier, the winner) has no surroundings to
 * give it shape: deeper shade, brighter light, and no jump between the 16
 * directions while it turns. */
static float *
PosedShadedots(float yaw)
{
	static float posed[256];
	float turn = yaw * (SHADEDOT_QUANT / 360.0f), part = turn - floorf(turn);
	int at = (int)floorf(turn);
	const float *from = r_avertexnormal_dots[at & (SHADEDOT_QUANT - 1)];
	const float *to = r_avertexnormal_dots[(at + 1) & (SHADEDOT_QUANT - 1)];

	for (int i = 0; i < 256; ++i)
	{
		float light = from[i] + (to[i] - from[i]) * part;

		posed[i] = 0.2f + 0.65f * light * light * light;
	}
	return posed;
}

/*
 * Interpolates between two frames and origins
 */
static void
DrawAliasFrameLerp(const gl3model_t *model, dmdl_t *paliashdr, entity_t* entity, vec3_t shadelight)
{
	GLenum type;
	double prep_started = PP_PerfNow();
	float l;
	daliasframe_t *frame, *oldframe;
	dtrivertx_t *v, *ov, *verts;
	int *order;
	int count;
	float alpha;
	vec3_t move, delta, vectors[3];
	vec3_t frontv, backv;
	int i;
	int index_xyz;
	float backlerp = entity->backlerp;
	float frontlerp = 1.0 - backlerp;
	float *lerp;
	// draw without texture? used for quad damage effect etc, I think
	qboolean colorOnly = 0 != (entity->flags &
			(RF_SHELL_RED | RF_SHELL_GREEN | RF_SHELL_BLUE | RF_SHELL_DOUBLE |
			 RF_SHELL_HALF_DAM));

	// TODO: maybe we could somehow store the non-rotated normal and do the dot in shader?
	float* shadedots = r_avertexnormal_dots[((int)(entity->angles[1] *
				(SHADEDOT_QUANT / 360.0))) & (SHADEDOT_QUANT - 1)];

	if (gl3_plastic->value && (r_newrefdef.rdflags & RDF_NOWORLDMODEL))
	{
		shadedots = PosedShadedots(entity->angles[1]);
	}

	frame = (daliasframe_t *)((byte *)paliashdr + paliashdr->ofs_frames
							  + entity->frame * paliashdr->framesize);
	verts = v = frame->verts;

	oldframe = (daliasframe_t *)((byte *)paliashdr + paliashdr->ofs_frames
				+ entity->oldframe * paliashdr->framesize);
	ov = oldframe->verts;

	order = (int *)((byte *)paliashdr + paliashdr->ofs_glcmds);

	if (entity->flags & RF_TRANSLUCENT)
	{
		alpha = entity->alpha * 0.666f;
	}
	else
	{
		alpha = 1.0;
	}

	if (colorOnly)
	{
		GL3_UseProgram(gl3state.si3DaliasColor.shaderProgram);
	}
	else
	{
		GL3_UseProgram(gl3state.si3Dalias.shaderProgram);
	}

	if(gl3_colorlight->value == 0.0f)
	{
		float avg = 0.333333f * (shadelight[0]+shadelight[1]+shadelight[2]);
		shadelight[0] = shadelight[1] = shadelight[2] = avg;
	}

	/* move should be the delta back to the previous frame * backlerp */
	VectorSubtract(entity->oldorigin, entity->origin, delta);
	AngleVectors(entity->angles, vectors[0], vectors[1], vectors[2]);

	move[0] = DotProduct(delta, vectors[0]); /* forward */
	move[1] = -DotProduct(delta, vectors[1]); /* left */
	move[2] = DotProduct(delta, vectors[2]); /* up */

	VectorAdd(move, oldframe->translate, move);

	for (i = 0; i < 3; i++)
	{
		move[i] = backlerp * move[i] + frontlerp * frame->translate[i];

		frontv[i] = frontlerp * frame->scale[i];
		backv[i] = backlerp * oldframe->scale[i];
	}

	lerp = s_lerped[0];

	qboolean static_pose = model->aliascache && model->aliascache->static_xyz &&
		!colorOnly && VectorCompare(entity->origin, entity->oldorigin);
	if (!static_pose)
	{
		pp_alias_pose_key_t key = {0};
		key.frame = entity->frame; key.oldframe = entity->oldframe; key.shell = colorOnly;
		VectorCopy(move, key.move); VectorCopy(frontv, key.front); VectorCopy(backv, key.back);
		const float *cached_pose = Mod_FindAliasPose(model->aliascache, &key);
		if (cached_pose)
		{
			memcpy(s_lerped, cached_pose, paliashdr->num_xyz*sizeof(s_lerped[0]));
			PP_PERF(pose_cache_hits, 1);
		}
		else
		{
			LerpVerts(colorOnly, paliashdr->num_xyz, v, ov, verts, lerp, move, frontv, backv);
			Mod_SaveAliasPose(model->aliascache, &key, lerp);
			PP_PERF(pose_vertices, paliashdr->num_xyz);
		}
	}
	if (model->aliascache)
	{
		DrawAliasCached(model, entity, verts, shadedots, shadelight, alpha, colorOnly, static_pose, prep_started);
		return;
	}
	PP_PERF(topology_builds, 1);

	YQ2_STATIC_ASSERT(sizeof(gl3_alias_vtx_t) == 9*sizeof(GLfloat), "invalid gl3_alias_vtx_t size");

	// all the triangle fans and triangle strips of this model will be converted to
	// just triangles: the vertices stay the same and are batched in vtxBuf,
	// but idxBuf will contain indices to draw them all as GL_TRIANGLE
	// this way there's only one draw call (and two glBufferData() calls)
	// instead of (at least) dozens. *greatly* improves performance.

	// so first clear out the data from last call to this function
	// (the buffers are static global so we don't have malloc()/free() for each rendered model)
	da_clear(vtxBuf);
	da_clear(idxBuf);

	while (1)
	{
		GLushort nextVtxIdx = da_count(vtxBuf);

		/* get the vertex count and primitive type */
		count = *order++;

		if (!count)
		{
			break; /* done */
		}

		if (count < 0)
		{
			count = -count;

			type = GL_TRIANGLE_FAN;
		}
		else
		{
			type = GL_TRIANGLE_STRIP;
		}

		gl3_alias_vtx_t* buf = da_addn_uninit(vtxBuf, count);

		if (colorOnly)
		{
			int i;
			for(i=0; i<count; ++i)
			{
				int j=0;
				gl3_alias_vtx_t* cur = &buf[i];
				index_xyz = order[2];
				order += 3;

				for(j=0; j<3; ++j)
				{
					cur->pos[j] = s_lerped[index_xyz][j];
					cur->color[j] = shadelight[j];
				}
				cur->color[3] = alpha;
			}
		}
		else
		{
			int i;
			for(i=0; i<count; ++i)
			{
				int j=0;
				gl3_alias_vtx_t* cur = &buf[i];
				/* texture coordinates come from the draw list */
				cur->texCoord[0] = ((float *) order)[0];
				cur->texCoord[1] = ((float *) order)[1];

				index_xyz = order[2];

				order += 3;

				/* normals and vertexes come from the frame list */
				// shadedots is set above according to rotation (around Z axis I think)
				// to one of 16 (SHADEDOT_QUANT) presets in r_avertexnormal_dots
				l = shadedots[verts[index_xyz].lightnormalindex];

				for(j=0; j<3; ++j)
				{
					cur->pos[j] = s_lerped[index_xyz][j];
					cur->color[j] = l * shadelight[j];
				}
				cur->color[3] = alpha;
			}
		}

		// translate triangle fan/strip to just triangle indices
		if(type == GL_TRIANGLE_FAN)
		{
			GLushort i;
			for(i=1; i < count-1; ++i)
			{
				GLushort* add = da_addn_uninit(idxBuf, 3);

				add[0] = nextVtxIdx;
				add[1] = nextVtxIdx+i;
				add[2] = nextVtxIdx+i+1;
			}
		}
		else // triangle strip
		{
			GLushort i;
			for(i=1; i < count-2; i+=2)
			{
				// add two triangles at once, because the vertex order is different
				// for odd vs even triangles
				GLushort* add = da_addn_uninit(idxBuf, 6);

				add[0] = nextVtxIdx + i-1;
				add[1] = nextVtxIdx + i;
				add[2] = nextVtxIdx + i+1;

				add[3] = nextVtxIdx + i;
				add[4] = nextVtxIdx + i+2;
				add[5] = nextVtxIdx + i+1;
			}
			// add remaining triangle, if any
			if(i < count-1)
			{
				GLushort* add = da_addn_uninit(idxBuf, 3);

				add[0] = nextVtxIdx + i-1;
				add[1] = nextVtxIdx + i;
				add[2] = nextVtxIdx + i+1;
			}
		}
	}

	GL3_BindVAO(gl3state.vaoAlias);
	GL3_BindVBO(gl3state.vboAlias);

	glBufferData(GL_ARRAY_BUFFER, da_count(vtxBuf)*sizeof(gl3_alias_vtx_t), vtxBuf.p, GL_STREAM_DRAW);
	PP_PERF(dynamic_vertex_bytes, da_count(vtxBuf)*sizeof(gl3_alias_vtx_t));
	GL3_BindEBO(gl3state.eboAlias);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, da_count(idxBuf)*sizeof(GLushort), idxBuf.p, GL_STREAM_DRAW);
	PP_PERF(dynamic_index_bytes, da_count(idxBuf)*sizeof(GLushort));
	PP_DrawElements(GL_TRIANGLES, da_count(idxBuf), GL_UNSIGNED_SHORT, NULL);
	PP_RENDER_COUNT(model_triangles, da_count(idxBuf)/3);
}

static void
DrawAliasShadow(gl3_shadowinfo_t* shadowInfo)
{
	GLenum type;
	int *order;
	vec3_t point;
	float height = 0, lheight;
	int count;

	dmdl_t* paliashdr = shadowInfo->paliashdr;
	entity_t* entity = shadowInfo->entity;
	const gl3model_t *model = shadowInfo->model;
	const pp_alias_cache_t *cache = model->aliascache;
	qboolean static_pose = cache && cache->static_xyz && VectorCompare(entity->origin, entity->oldorigin);
	double prep_started = PP_PerfNow();

	vec3_t shadevector;
	VectorCopy(shadowInfo->shadevector, shadevector);

	// all in this scope is to set s_lerped
	{
		daliasframe_t *frame, *oldframe;
		dtrivertx_t *v, *ov, *verts;
		float backlerp = entity->backlerp;
		float frontlerp = 1.0f - backlerp;
		vec3_t move, delta, vectors[3];
		vec3_t frontv, backv;
		int i;

		frame = (daliasframe_t *)((byte *)paliashdr + paliashdr->ofs_frames
								  + entity->frame * paliashdr->framesize);
		verts = v = frame->verts;

		oldframe = (daliasframe_t *)((byte *)paliashdr + paliashdr->ofs_frames
					+ entity->oldframe * paliashdr->framesize);
		ov = oldframe->verts;

		/* move should be the delta back to the previous frame * backlerp */
		VectorSubtract(entity->oldorigin, entity->origin, delta);
		AngleVectors(entity->angles, vectors[0], vectors[1], vectors[2]);

		move[0] = DotProduct(delta, vectors[0]); /* forward */
		move[1] = -DotProduct(delta, vectors[1]); /* left */
		move[2] = DotProduct(delta, vectors[2]); /* up */

		VectorAdd(move, oldframe->translate, move);

		for (i = 0; i < 3; i++)
		{
			move[i] = backlerp * move[i] + frontlerp * frame->translate[i];

			frontv[i] = frontlerp * frame->scale[i];
			backv[i] = backlerp * oldframe->scale[i];
		}

		// false: don't extrude vertices for powerup - this means the powerup shell
		//  is not seen in the shadow, only the underlying model..
		if (!static_pose)
		{
			pp_alias_pose_key_t key = {0};
			key.frame = entity->frame; key.oldframe = entity->oldframe;
			VectorCopy(move, key.move); VectorCopy(frontv, key.front); VectorCopy(backv, key.back);
			const float *cached_pose = Mod_FindAliasPose(model->aliascache, &key);
			if (cached_pose)
			{
				memcpy(s_lerped, cached_pose, paliashdr->num_xyz*sizeof(s_lerped[0]));
				PP_PERF(pose_cache_hits, 1);
			}
			else
			{
				LerpVerts(false, paliashdr->num_xyz, v, ov, verts, s_lerped[0], move, frontv, backv);
				Mod_SaveAliasPose(model->aliascache, &key, s_lerped[0]);
				PP_PERF(pose_vertices, paliashdr->num_xyz);
			}
		}
	}

	lheight = entity->origin[2] - shadowInfo->lightspot[2];
	order = (int *)((byte *)paliashdr + paliashdr->ofs_glcmds);
	height = -lheight + 0.1f;

	// GL1 uses alpha 0.5, but in GL3 0.3 looks better
	GLfloat color[4] = {0, 0, 0, 0.3};

	// draw the shadow in a single draw call, just like the model

	da_clear(vtxBuf);
	da_clear(idxBuf);
	if (cache)
	{
		const pp_alias_topology_t *mesh = cache->topology;
		gl3_alias_vtx_t *buf = da_addn_uninit(vtxBuf, mesh->num_vertices);
		for (unsigned i = 0; i < mesh->num_vertices; ++i)
		{
			const float *position = static_pose ? cache->static_xyz+i*3 : s_lerped[mesh->source[i]];
			buf[i].pos[0] = position[0]-shadevector[0]*(position[2]+lheight);
			buf[i].pos[1] = position[1]-shadevector[1]*(position[2]+lheight);
			buf[i].pos[2] = height;
			memcpy(buf[i].color, color, sizeof(color));
		}
		PP_PERF(model_ms, PP_PerfNow()-prep_started);
		GL3_BindVAO(gl3state.vaoAlias);
		GL3_BindVBO(gl3state.vboAlias);
		glBufferData(GL_ARRAY_BUFFER, mesh->num_vertices*sizeof(*buf), buf, GL_STREAM_DRAW);
		GL3_BindEBO(model->alias_ebo);
		PP_DrawElements(GL_TRIANGLES, mesh->num_indices, GL_UNSIGNED_SHORT, NULL);
		PP_PERF(dynamic_vertex_bytes, mesh->num_vertices*sizeof(*buf));
		PP_RENDER_COUNT(model_triangles, mesh->num_indices/3);
			return;
	}
	PP_PERF(topology_builds, 1);
	while (1)
	{
		int i, j;
		GLushort nextVtxIdx = da_count(vtxBuf);

		/* get the vertex count and primitive type */
		count = *order++;

		if (!count)
		{
			break; /* done */
		}

		if (count < 0)
		{
			count = -count;

			type = GL_TRIANGLE_FAN;
		}
		else
		{
			type = GL_TRIANGLE_STRIP;
		}

		gl3_alias_vtx_t* buf = da_addn_uninit(vtxBuf, count);

		for(i=0; i<count; ++i)
		{
			/* normals and vertexes come from the frame list */
			VectorCopy(s_lerped[order[2]], point);

			point[0] -= shadevector[0] * (point[2] + lheight);
			point[1] -= shadevector[1] * (point[2] + lheight);
			point[2] = height;

			VectorCopy(point, buf[i].pos);

			for(j=0; j<4; ++j)  buf[i].color[j] = color[j];

			order += 3;
		}

		// translate triangle fan/strip to just triangle indices
		if(type == GL_TRIANGLE_FAN)
		{
			GLushort i;
			for(i=1; i < count-1; ++i)
			{
				GLushort* add = da_addn_uninit(idxBuf, 3);

				add[0] = nextVtxIdx;
				add[1] = nextVtxIdx+i;
				add[2] = nextVtxIdx+i+1;
			}
		}
		else // triangle strip
		{
			GLushort i;
			for(i=1; i < count-2; i+=2)
			{
				// add two triangles at once, because the vertex order is different
				// for odd vs even triangles
				GLushort* add = da_addn_uninit(idxBuf, 6);

				add[0] = nextVtxIdx + i-1;
				add[1] = nextVtxIdx + i;
				add[2] = nextVtxIdx + i+1;

				add[3] = nextVtxIdx + i;
				add[4] = nextVtxIdx + i+2;
				add[5] = nextVtxIdx + i+1;
			}
			// add remaining triangle, if any
			if(i < count-1)
			{
				GLushort* add = da_addn_uninit(idxBuf, 3);

				add[0] = nextVtxIdx + i-1;
				add[1] = nextVtxIdx + i;
				add[2] = nextVtxIdx + i+1;
			}
		}
	}

	GL3_BindVAO(gl3state.vaoAlias);
	GL3_BindVBO(gl3state.vboAlias);

	glBufferData(GL_ARRAY_BUFFER, da_count(vtxBuf)*sizeof(gl3_alias_vtx_t), vtxBuf.p, GL_STREAM_DRAW);
	PP_PERF(dynamic_vertex_bytes, da_count(vtxBuf)*sizeof(gl3_alias_vtx_t));
	GL3_BindEBO(gl3state.eboAlias);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, da_count(idxBuf)*sizeof(GLushort), idxBuf.p, GL_STREAM_DRAW);
	PP_PERF(dynamic_index_bytes, da_count(idxBuf)*sizeof(GLushort));
	PP_DrawElements(GL_TRIANGLES, da_count(idxBuf), GL_UNSIGNED_SHORT, NULL);
	PP_RENDER_COUNT(model_triangles, da_count(idxBuf)/3);
}

static qboolean
CullAliasModel(vec3_t bbox[8], entity_t *e)
{
	int i;
	vec3_t mins, maxs;
	dmdl_t *paliashdr;
	vec3_t vectors[3];
	vec3_t thismins, oldmins, thismaxs, oldmaxs;
	daliasframe_t *pframe, *poldframe;
	vec3_t angles;

	gl3model_t* model = e->model;

	paliashdr = (dmdl_t *)model->extradata;

	if ((e->frame >= paliashdr->num_frames) || (e->frame < 0))
	{
		Com_DPrintf("R_CullAliasModel %s: no such frame %d\n",
				model->name, e->frame);
		e->frame = 0;
	}

	if ((e->oldframe >= paliashdr->num_frames) || (e->oldframe < 0))
	{
		Com_DPrintf("R_CullAliasModel %s: no such oldframe %d\n",
				model->name, e->oldframe);
		e->oldframe = 0;
	}

	pframe = (daliasframe_t *)((byte *)paliashdr + paliashdr->ofs_frames +
			e->frame * paliashdr->framesize);

	poldframe = (daliasframe_t *)((byte *)paliashdr + paliashdr->ofs_frames +
			e->oldframe * paliashdr->framesize);

	/* compute axially aligned mins and maxs */
	if (pframe == poldframe)
	{
		for (i = 0; i < 3; i++)
		{
			mins[i] = pframe->translate[i];
			maxs[i] = mins[i] + pframe->scale[i] * 255;
		}
	}
	else
	{
		for (i = 0; i < 3; i++)
		{
			thismins[i] = pframe->translate[i];
			thismaxs[i] = thismins[i] + pframe->scale[i] * 255;

			oldmins[i] = poldframe->translate[i];
			oldmaxs[i] = oldmins[i] + poldframe->scale[i] * 255;

			if (thismins[i] < oldmins[i])
			{
				mins[i] = thismins[i];
			}
			else
			{
				mins[i] = oldmins[i];
			}

			if (thismaxs[i] > oldmaxs[i])
			{
				maxs[i] = thismaxs[i];
			}
			else
			{
				maxs[i] = oldmaxs[i];
			}
		}
	}

	/* compute a full bounding box */
	for (i = 0; i < 8; i++)
	{
		vec3_t tmp;

		if (i & 1)
		{
			tmp[0] = mins[0];
		}
		else
		{
			tmp[0] = maxs[0];
		}

		if (i & 2)
		{
			tmp[1] = mins[1];
		}
		else
		{
			tmp[1] = maxs[1];
		}

		if (i & 4)
		{
			tmp[2] = mins[2];
		}
		else
		{
			tmp[2] = maxs[2];
		}

		VectorCopy(tmp, bbox[i]);
	}

	/* rotate the bounding box */
	VectorCopy(e->angles, angles);
#ifdef PP_VR
	/* The alias draw negates roll. Use its full model-to-world basis when
	 * a controller rolls and pitches together near the edge of either eye. */
	angles[ROLL] = -angles[ROLL];
#else
	angles[YAW] = -angles[YAW];
#endif
	AngleVectors(angles, vectors[0], vectors[1], vectors[2]);

	for (i = 0; i < 8; i++)
	{
		vec3_t tmp;

		VectorCopy(bbox[i], tmp);

#ifdef PP_VR
		VectorScale(vectors[0], tmp[0], bbox[i]);
		VectorMA(bbox[i], -tmp[1], vectors[1], bbox[i]);
		VectorMA(bbox[i], tmp[2], vectors[2], bbox[i]);
#else
		bbox[i][0] = DotProduct(vectors[0], tmp);
		bbox[i][1] = -DotProduct(vectors[1], tmp);
		bbox[i][2] = DotProduct(vectors[2], tmp);
#endif

		VectorAdd(e->origin, bbox[i], bbox[i]);
	}

	int p, f, aggregatemask = ~0;

	for (p = 0; p < 8; p++)
	{
		int mask = 0;

		for (f = 0; f < 4; f++)
		{
			float dp = DotProduct(frustum[f].normal, bbox[p]);

			if ((dp - frustum[f].dist) < 0)
			{
				mask |= (1 << f);
			}
		}

		aggregatemask &= mask;
	}

	if (aggregatemask)
	{
		return true;
	}

	return false;
}

void
GL3_DrawAliasModel(entity_t *entity, const gl3model_t *model)
{
	int i;
	dmdl_t *paliashdr;
	float an;
	vec3_t bbox[8];
	vec3_t shadelight;
	vec3_t shadevector;
	gl3image_t *skin;
	hmm_mat4 origProjViewMat = {0}; // use for left-handed rendering
	// used to restore ModelView matrix after changing it for this entities position/rotation
	hmm_mat4 origModelMat = {0};

	if (!(entity->flags & RF_WEAPONMODEL))
	{
		if (CullAliasModel(bbox, entity))
		{
			return;
		}
	}

	if (entity->flags & RF_WEAPONMODEL)
	{
		if (gl_lefthand->value == 2)
		{
			return;
		}
	}

	paliashdr = (dmdl_t *)model->extradata;

	/* get lighting information */
	if (entity->flags &
		(RF_SHELL_HALF_DAM | RF_SHELL_GREEN | RF_SHELL_RED |
		 RF_SHELL_BLUE | RF_SHELL_DOUBLE))
	{
		VectorClear(shadelight);

		if (entity->flags & RF_SHELL_HALF_DAM)
		{
			shadelight[0] = 0.56;
			shadelight[1] = 0.59;
			shadelight[2] = 0.45;
		}

		if (entity->flags & RF_SHELL_DOUBLE)
		{
			shadelight[0] = 0.9;
			shadelight[1] = 0.7;
		}

		if (entity->flags & RF_SHELL_RED)
		{
			shadelight[0] = 1.0;
		}

		if (entity->flags & RF_SHELL_GREEN)
		{
			shadelight[1] = 1.0;
		}

		if (entity->flags & RF_SHELL_BLUE)
		{
			shadelight[2] = 1.0;
		}
	}
	else if (entity->flags & RF_FULLBRIGHT)
	{
		for (i = 0; i < 3; i++)
		{
			shadelight[i] = 1.0;
		}
	}
	else
	{
		GL3_LightPoint(entity, entity->origin, shadelight);

		/* player lighting hack for communication back to server */
		if (entity->flags & RF_WEAPONMODEL)
		{
			/* pick the greatest component, which should be
			   the same as the mono value returned by software */
			if (shadelight[0] > shadelight[1])
			{
				if (shadelight[0] > shadelight[2])
				{
					r_lightlevel->value = 150 * shadelight[0];
				}
				else
				{
					r_lightlevel->value = 150 * shadelight[2];
				}
			}
			else
			{
				if (shadelight[1] > shadelight[2])
				{
					r_lightlevel->value = 150 * shadelight[1];
				}
				else
				{
					r_lightlevel->value = 150 * shadelight[2];
				}
			}
		}
	}

	if (entity->skin) R_AfterglowLighting(entity->skin->name, entity->flags, shadelight);
	if (entity->flags & RF_MINLIGHT)
	{
		for (i = 0; i < 3; i++)
		{
			if (shadelight[i] > 0.1)
			{
				break;
			}
		}

		if (i == 3)
		{
			shadelight[0] = 0.1;
			shadelight[1] = 0.1;
			shadelight[2] = 0.1;
		}
	}

	if (entity->flags & RF_GLOW)
	{
		/* bonus items will pulse with time */
		float scale;
		float min;

		scale = 0.1 * sin(r_newrefdef.time * 7);

		for (i = 0; i < 3; i++)
		{
			min = shadelight[i] * 0.8;
			shadelight[i] += scale;

			if (shadelight[i] < min)
			{
				shadelight[i] = min;
			}
		}
	}

	// Note: gl_overbrightbits are now applied in shader.

	if (entity->flags & RF_PP_INFECTED)
		VectorClear(shadelight);

	/* ir goggles color override */
	if ((r_newrefdef.rdflags & RDF_IRGOGGLES) && (entity->flags & RF_IR_VISIBLE))
	{
		shadelight[0] = 1.0;
		shadelight[1] = 0.0;
		shadelight[2] = 0.0;
	}

	an = entity->angles[1] / 180 * M_PI;
	shadevector[0] = cos(-an);
	shadevector[1] = sin(-an);
	shadevector[2] = 1;
	VectorNormalize(shadevector);

	/* locate the proper data */
	c_alias_polys += paliashdr->num_tris;

	/* draw all the triangles */
	if (entity->flags & RF_DEPTHHACK)
	{
		/* hack the depth range to prevent view model from poking into walls */
		glDepthRange(gl3depthmin, gl3depthmin + 0.3 * (gl3depthmax - gl3depthmin));
	}

	if (entity->flags & RF_WEAPONMODEL)
	{
		origProjViewMat = gl3state.uni3DData.transProjViewMat4;
		gl3state.uni3DData.transProjViewMat4 = GL3_WeaponProjection(entity->flags);
		if (R_WeaponMirrored(entity->flags, gl_lefthand->value))
		{
			glCullFace(GL_BACK);
		}
	}


	//glPushMatrix();
	origModelMat = gl3state.uni3DData.transModelMat4;

	entity->angles[PITCH] = -entity->angles[PITCH];
	GL3_RotateForEntity(entity);
	entity->angles[PITCH] = -entity->angles[PITCH];


	/* select skin */
	if (entity->skin)
	{
		skin = entity->skin; /* custom player skin */
	}
	else
	{
		if (entity->skinnum >= MAX_MD2SKINS)
		{
			skin = model->skins[0];
		}
		else
		{
			skin = model->skins[entity->skinnum];

			if (!skin)
			{
				skin = model->skins[0];
			}
		}
	}

	if (!skin)
	{
		skin = gl3_notexture; /* fallback... */
	}

	GL3_Bind(skin->texnum);

	if (entity->flags & RF_TRANSLUCENT)
	{
		glEnable(GL_BLEND);
	}


	if ((entity->frame >= paliashdr->num_frames) ||
		(entity->frame < 0))
	{
		Com_DPrintf("R_DrawAliasModel %s: no such frame %d\n",
				model->name, entity->frame);
		entity->frame = 0;
		entity->oldframe = 0;
	}

	if ((entity->oldframe >= paliashdr->num_frames) ||
		(entity->oldframe < 0))
	{
		Com_DPrintf("R_DrawAliasModel %s: no such oldframe %d\n",
				model->name, entity->oldframe);
		entity->frame = 0;
		entity->oldframe = 0;
	}

	DrawAliasFrameLerp(model, paliashdr, entity, shadelight);

	//glPopMatrix();
	gl3state.uni3DData.transModelMat4 = origModelMat;
	GL3_UpdateUBO3D();

	if (entity->flags & RF_WEAPONMODEL)
	{
		gl3state.uni3DData.transProjViewMat4 = origProjViewMat;
		GL3_UpdateUBO3D();
		if (R_WeaponMirrored(entity->flags, gl_lefthand->value))
			glCullFace(GL_FRONT);
	}

	if (entity->flags & RF_TRANSLUCENT)
	{
		glDisable(GL_BLEND);
	}

	if (entity->flags & RF_DEPTHHACK)
	{
		glDepthRange(gl3depthmin, gl3depthmax);
	}

	if (gl_shadows->value && gl3config.stencil && !(entity->flags & (RF_TRANSLUCENT | RF_WEAPONMODEL | RF_NOSHADOW)))
	{
		gl3_shadowinfo_t si = {0};
		VectorCopy(lightspot, si.lightspot);
		VectorCopy(shadevector, si.shadevector);
		si.paliashdr = paliashdr;
		si.entity = entity;
		si.model = model;

		da_push(shadowModels, si);
	}
}

void GL3_ResetShadowAliasModels(void)
{
	da_clear(shadowModels);
}

void GL3_DrawAliasShadows(void)
{
	size_t numShadowModels = da_count(shadowModels);
	if(numShadowModels == 0)
	{
		return;
	}

	//glPushMatrix();
	hmm_mat4 oldMat = gl3state.uni3DData.transModelMat4;

	glEnable(GL_BLEND);
	GL3_UseProgram(gl3state.si3DaliasColor.shaderProgram);

	if (gl3config.stencil)
	{
		glEnable(GL_STENCIL_TEST);
		glStencilFunc(GL_EQUAL, 1, 2);
		glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
	}

	for(size_t i=0; i<numShadowModels; ++i)
	{
		gl3_shadowinfo_t* si = &shadowModels.p[i]; // XXX da_getptr(shadowModels, i);
		entity_t* e = si->entity;

		/* don't rotate shadows on ungodly axes */
		//glTranslatef(e->origin[0], e->origin[1], e->origin[2]);
		//glRotatef(e->angles[1], 0, 0, 1);
		hmm_mat4 rotTransMat = HMM_Rotate(e->angles[1], HMM_Vec3(0, 0, 1));
		VectorCopy(e->origin, rotTransMat.Elements[3]);
		gl3state.uni3DData.transModelMat4 = HMM_MultiplyMat4(oldMat, rotTransMat);
		GL3_UpdateUBO3D();

		DrawAliasShadow(si);
	}

	if (gl3config.stencil)
	{
		glDisable(GL_STENCIL_TEST);
	}

	glDisable(GL_BLEND);

	//glPopMatrix();
	gl3state.uni3DData.transModelMat4 = oldMat;
	GL3_UpdateUBO3D();
}

