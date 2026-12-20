// D3DX9 math: the non-inline functions the client references (row vectors, left-handed, like D3DX).
// Every function tolerates pOut aliasing an input: results are computed into locals first.
#include <d3dx9.h>
#include <cmath>

static D3DXMATRIX ident() { D3DXMATRIX m; D3DXMatrixIdentity(&m); return m; }

D3DXMATRIX* WINAPI D3DXMatrixMultiply(D3DXMATRIX* out, const D3DXMATRIX* a, const D3DXMATRIX* b) {
    D3DXMATRIX r;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            r.m[i][j] = a->m[i][0] * b->m[0][j] + a->m[i][1] * b->m[1][j] + a->m[i][2] * b->m[2][j] + a->m[i][3] * b->m[3][j];
    *out = r;
    return out;
}

D3DXMATRIX* WINAPI D3DXMatrixTranspose(D3DXMATRIX* out, const D3DXMATRIX* m) {
    D3DXMATRIX r;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) r.m[i][j] = m->m[j][i];
    *out = r;
    return out;
}

FLOAT WINAPI D3DXMatrixDeterminant(const D3DXMATRIX* m) {
    const float(*a)[4] = m->m;
    float s0 = a[0][0] * a[1][1] - a[1][0] * a[0][1], s1 = a[0][0] * a[1][2] - a[1][0] * a[0][2];
    float s2 = a[0][0] * a[1][3] - a[1][0] * a[0][3], s3 = a[0][1] * a[1][2] - a[1][1] * a[0][2];
    float s4 = a[0][1] * a[1][3] - a[1][1] * a[0][3], s5 = a[0][2] * a[1][3] - a[1][2] * a[0][3];
    float c5 = a[2][2] * a[3][3] - a[3][2] * a[2][3], c4 = a[2][1] * a[3][3] - a[3][1] * a[2][3];
    float c3 = a[2][1] * a[3][2] - a[3][1] * a[2][2], c2 = a[2][0] * a[3][3] - a[3][0] * a[2][3];
    float c1 = a[2][0] * a[3][2] - a[3][0] * a[2][2], c0 = a[2][0] * a[3][1] - a[3][0] * a[2][1];
    return s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
}

// Returns NULL (and leaves *out untouched) for a singular matrix; *det is written either way.
D3DXMATRIX* WINAPI D3DXMatrixInverse(D3DXMATRIX* out, FLOAT* det, const D3DXMATRIX* m) {
    const float(*a)[4] = m->m;
    float s0 = a[0][0] * a[1][1] - a[1][0] * a[0][1], s1 = a[0][0] * a[1][2] - a[1][0] * a[0][2];
    float s2 = a[0][0] * a[1][3] - a[1][0] * a[0][3], s3 = a[0][1] * a[1][2] - a[1][1] * a[0][2];
    float s4 = a[0][1] * a[1][3] - a[1][1] * a[0][3], s5 = a[0][2] * a[1][3] - a[1][2] * a[0][3];
    float c5 = a[2][2] * a[3][3] - a[3][2] * a[2][3], c4 = a[2][1] * a[3][3] - a[3][1] * a[2][3];
    float c3 = a[2][1] * a[3][2] - a[3][1] * a[2][2], c2 = a[2][0] * a[3][3] - a[3][0] * a[2][3];
    float c1 = a[2][0] * a[3][2] - a[3][0] * a[2][2], c0 = a[2][0] * a[3][1] - a[3][0] * a[2][1];
    float d = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
    if (det) *det = d;
    if (d == 0.0f) return NULL;
    float k = 1.0f / d;
    D3DXMATRIX r;
    r.m[0][0] = (a[1][1] * c5 - a[1][2] * c4 + a[1][3] * c3) * k;
    r.m[0][1] = (-a[0][1] * c5 + a[0][2] * c4 - a[0][3] * c3) * k;
    r.m[0][2] = (a[3][1] * s5 - a[3][2] * s4 + a[3][3] * s3) * k;
    r.m[0][3] = (-a[2][1] * s5 + a[2][2] * s4 - a[2][3] * s3) * k;
    r.m[1][0] = (-a[1][0] * c5 + a[1][2] * c2 - a[1][3] * c1) * k;
    r.m[1][1] = (a[0][0] * c5 - a[0][2] * c2 + a[0][3] * c1) * k;
    r.m[1][2] = (-a[3][0] * s5 + a[3][2] * s2 - a[3][3] * s1) * k;
    r.m[1][3] = (a[2][0] * s5 - a[2][2] * s2 + a[2][3] * s1) * k;
    r.m[2][0] = (a[1][0] * c4 - a[1][1] * c2 + a[1][3] * c0) * k;
    r.m[2][1] = (-a[0][0] * c4 + a[0][1] * c2 - a[0][3] * c0) * k;
    r.m[2][2] = (a[3][0] * s4 - a[3][1] * s2 + a[3][3] * s0) * k;
    r.m[2][3] = (-a[2][0] * s4 + a[2][1] * s2 - a[2][3] * s0) * k;
    r.m[3][0] = (-a[1][0] * c3 + a[1][1] * c1 - a[1][2] * c0) * k;
    r.m[3][1] = (a[0][0] * c3 - a[0][1] * c1 + a[0][2] * c0) * k;
    r.m[3][2] = (-a[3][0] * s3 + a[3][1] * s1 - a[3][2] * s0) * k;
    r.m[3][3] = (a[2][0] * s3 - a[2][1] * s1 + a[2][2] * s0) * k;
    *out = r;
    return out;
}

D3DXMATRIX* WINAPI D3DXMatrixTranslation(D3DXMATRIX* out, FLOAT x, FLOAT y, FLOAT z) {
    *out = ident();
    out->_41 = x; out->_42 = y; out->_43 = z;
    return out;
}

D3DXMATRIX* WINAPI D3DXMatrixScaling(D3DXMATRIX* out, FLOAT x, FLOAT y, FLOAT z) {
    *out = ident();
    out->_11 = x; out->_22 = y; out->_33 = z;
    return out;
}

D3DXMATRIX* WINAPI D3DXMatrixRotationX(D3DXMATRIX* out, FLOAT a) {
    float s = sinf(a), c = cosf(a);
    *out = ident();
    out->_22 = c; out->_23 = s; out->_32 = -s; out->_33 = c;
    return out;
}

D3DXMATRIX* WINAPI D3DXMatrixRotationY(D3DXMATRIX* out, FLOAT a) {
    float s = sinf(a), c = cosf(a);
    *out = ident();
    out->_11 = c; out->_13 = -s; out->_31 = s; out->_33 = c;
    return out;
}

D3DXMATRIX* WINAPI D3DXMatrixRotationZ(D3DXMATRIX* out, FLOAT a) {
    float s = sinf(a), c = cosf(a);
    *out = ident();
    out->_11 = c; out->_12 = s; out->_21 = -s; out->_22 = c;
    return out;
}

D3DXMATRIX* WINAPI D3DXMatrixRotationAxis(D3DXMATRIX* out, const D3DXVECTOR3* v, FLOAT a) {
    D3DXVECTOR3 n;
    D3DXVec3Normalize(&n, v);
    float s = sinf(a), c = cosf(a), t = 1.0f - c;
    *out = ident();
    out->_11 = t * n.x * n.x + c;       out->_12 = t * n.x * n.y + s * n.z; out->_13 = t * n.x * n.z - s * n.y;
    out->_21 = t * n.x * n.y - s * n.z; out->_22 = t * n.y * n.y + c;       out->_23 = t * n.y * n.z + s * n.x;
    out->_31 = t * n.x * n.z + s * n.y; out->_32 = t * n.y * n.z - s * n.x; out->_33 = t * n.z * n.z + c;
    return out;
}

// Roll about Z, then pitch about X, then yaw about Y (row vectors: M = Rz * Rx * Ry).
D3DXMATRIX* WINAPI D3DXMatrixRotationYawPitchRoll(D3DXMATRIX* out, FLOAT yaw, FLOAT pitch, FLOAT roll) {
    float sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch), sr = sinf(roll), cr = cosf(roll);
    *out = ident();
    out->_11 = cr * cy + sr * sp * sy; out->_12 = sr * cp; out->_13 = sr * sp * cy - cr * sy;
    out->_21 = cr * sp * sy - sr * cy; out->_22 = cr * cp; out->_23 = sr * sy + cr * sp * cy;
    out->_31 = cp * sy;                out->_32 = -sp;     out->_33 = cp * cy;
    return out;
}

D3DXMATRIX* WINAPI D3DXMatrixRotationQuaternion(D3DXMATRIX* out, const D3DXQUATERNION* q) {
    float x = q->x, y = q->y, z = q->z, w = q->w;
    *out = ident();
    out->_11 = 1.0f - 2.0f * (y * y + z * z); out->_12 = 2.0f * (x * y + z * w);        out->_13 = 2.0f * (x * z - y * w);
    out->_21 = 2.0f * (x * y - z * w);        out->_22 = 1.0f - 2.0f * (x * x + z * z); out->_23 = 2.0f * (y * z + x * w);
    out->_31 = 2.0f * (x * z + y * w);        out->_32 = 2.0f * (y * z - x * w);        out->_33 = 1.0f - 2.0f * (x * x + y * y);
    return out;
}

D3DXMATRIX* WINAPI D3DXMatrixLookAtLH(D3DXMATRIX* out, const D3DXVECTOR3* eye, const D3DXVECTOR3* at, const D3DXVECTOR3* up) {
    D3DXVECTOR3 z = *at - *eye, x, y;
    D3DXVec3Normalize(&z, &z);
    D3DXVec3Cross(&x, up, &z);
    D3DXVec3Normalize(&x, &x);
    D3DXVec3Cross(&y, &z, &x);
    D3DXMATRIX r = ident();
    r._11 = x.x; r._12 = y.x; r._13 = z.x;
    r._21 = x.y; r._22 = y.y; r._23 = z.y;
    r._31 = x.z; r._32 = y.z; r._33 = z.z;
    r._41 = -D3DXVec3Dot(&x, eye); r._42 = -D3DXVec3Dot(&y, eye); r._43 = -D3DXVec3Dot(&z, eye);
    *out = r;
    return out;
}

D3DXMATRIX* WINAPI D3DXMatrixPerspectiveFovLH(D3DXMATRIX* out, FLOAT fovy, FLOAT aspect, FLOAT zn, FLOAT zf) {
    float ys = 1.0f / tanf(fovy / 2.0f);
    *out = ident();
    out->_11 = ys / aspect; out->_22 = ys;
    out->_33 = zf / (zf - zn); out->_34 = 1.0f;
    out->_43 = -zn * zf / (zf - zn); out->_44 = 0.0f;
    return out;
}

D3DXMATRIX* WINAPI D3DXMatrixOrthoLH(D3DXMATRIX* out, FLOAT w, FLOAT h, FLOAT zn, FLOAT zf) {
    *out = ident();
    out->_11 = 2.0f / w; out->_22 = 2.0f / h;
    out->_33 = 1.0f / (zf - zn); out->_43 = zn / (zn - zf);
    return out;
}

// Upper 3x3 = scaling * R(rot); translation = center - center * (scaling * R) + trans (what native d3dx9 returns;
// the SDK text "Ms * Mrc^-1 * Mr * Mrc * Mt" differs only when scaling != 1). Every pointer may be NULL.
D3DXMATRIX* WINAPI D3DXMatrixAffineTransformation(D3DXMATRIX* out, FLOAT scaling, const D3DXVECTOR3* center,
                                                  const D3DXQUATERNION* rot, const D3DXVECTOR3* trans) {
    D3DXMATRIX r = ident();
    if (rot) D3DXMatrixRotationQuaternion(&r, rot);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) r.m[i][j] *= scaling;
    if (center) {
        const D3DXVECTOR3& c = *center;
        r._41 = c.x - (c.x * r._11 + c.y * r._21 + c.z * r._31);
        r._42 = c.y - (c.x * r._12 + c.y * r._22 + c.z * r._32);
        r._43 = c.z - (c.x * r._13 + c.y * r._23 + c.z * r._33);
    }
    if (trans) {
        r._41 += trans->x; r._42 += trans->y; r._43 += trans->z;
    }
    *out = r;
    return out;
}

// ---------------------------------------------------------------- quaternions
// D3DX order: the result applies q1 first, then q2 (Hamilton product q2 * q1).
D3DXQUATERNION* WINAPI D3DXQuaternionMultiply(D3DXQUATERNION* out, const D3DXQUATERNION* a, const D3DXQUATERNION* b) {
    D3DXQUATERNION r;
    r.x = b->w * a->x + b->x * a->w + b->y * a->z - b->z * a->y;
    r.y = b->w * a->y - b->x * a->z + b->y * a->w + b->z * a->x;
    r.z = b->w * a->z + b->x * a->y - b->y * a->x + b->z * a->w;
    r.w = b->w * a->w - b->x * a->x - b->y * a->y - b->z * a->z;
    *out = r;
    return out;
}

D3DXQUATERNION* WINAPI D3DXQuaternionRotationAxis(D3DXQUATERNION* out, const D3DXVECTOR3* v, FLOAT a) {
    D3DXVECTOR3 n;
    D3DXVec3Normalize(&n, v);
    float s = sinf(a / 2.0f);
    *out = D3DXQUATERNION(n.x * s, n.y * s, n.z * s, cosf(a / 2.0f));
    return out;
}

D3DXQUATERNION* WINAPI D3DXQuaternionRotationYawPitchRoll(D3DXQUATERNION* out, FLOAT yaw, FLOAT pitch, FLOAT roll) {
    float sy = sinf(yaw / 2), cy = cosf(yaw / 2), sp = sinf(pitch / 2), cp = cosf(pitch / 2);
    float sr = sinf(roll / 2), cr = cosf(roll / 2);
    *out = D3DXQUATERNION(sy * cp * sr + cy * sp * cr, sy * cp * cr - cy * sp * sr,
                          cy * cp * sr - sy * sp * cr, cy * cp * cr + sy * sp * sr);
    return out;
}

D3DXQUATERNION* WINAPI D3DXQuaternionRotationMatrix(D3DXQUATERNION* out, const D3DXMATRIX* m) {
    D3DXQUATERNION q;
    float tr = m->_11 + m->_22 + m->_33;
    if (tr > 0.0f) {
        float s = sqrtf(tr + 1.0f) * 2.0f;
        q = D3DXQUATERNION((m->_23 - m->_32) / s, (m->_31 - m->_13) / s, (m->_12 - m->_21) / s, 0.25f * s);
    } else if (m->_11 >= m->_22 && m->_11 >= m->_33) {
        float s = sqrtf(1.0f + m->_11 - m->_22 - m->_33) * 2.0f;
        q = D3DXQUATERNION(0.25f * s, (m->_12 + m->_21) / s, (m->_13 + m->_31) / s, (m->_23 - m->_32) / s);
    } else if (m->_22 >= m->_33) {
        float s = sqrtf(1.0f + m->_22 - m->_11 - m->_33) * 2.0f;
        q = D3DXQUATERNION((m->_12 + m->_21) / s, 0.25f * s, (m->_23 + m->_32) / s, (m->_31 - m->_13) / s);
    } else {
        float s = sqrtf(1.0f + m->_33 - m->_11 - m->_22) * 2.0f;
        q = D3DXQUATERNION((m->_13 + m->_31) / s, (m->_23 + m->_32) / s, 0.25f * s, (m->_12 - m->_21) / s);
    }
    *out = q;
    return out;
}

// Shortest-arc slerp; falls back to lerp when the quaternions are nearly parallel.
D3DXQUATERNION* WINAPI D3DXQuaternionSlerp(D3DXQUATERNION* out, const D3DXQUATERNION* a, const D3DXQUATERNION* b, FLOAT t) {
    float dot = a->x * b->x + a->y * b->y + a->z * b->z + a->w * b->w, sign = 1.0f;
    if (dot < 0.0f) { dot = -dot; sign = -1.0f; }
    float wa = 1.0f - t, wb = t;
    if (1.0f - dot > 0.001f) {
        float th = acosf(dot), s = sinf(th);
        wa = sinf(th * (1.0f - t)) / s;
        wb = sinf(th * t) / s;
    }
    wb *= sign;
    *out = D3DXQUATERNION(wa * a->x + wb * b->x, wa * a->y + wb * b->y, wa * a->z + wb * b->z, wa * a->w + wb * b->w);
    return out;
}

// ---------------------------------------------------------------- vectors
D3DXVECTOR3* WINAPI D3DXVec3Normalize(D3DXVECTOR3* out, const D3DXVECTOR3* v) {
    float l = D3DXVec3Length(v);
    if (l == 0.0f) *out = D3DXVECTOR3(0, 0, 0);
    else *out = D3DXVECTOR3(v->x / l, v->y / l, v->z / l);
    return out;
}

D3DXVECTOR4* WINAPI D3DXVec4Normalize(D3DXVECTOR4* out, const D3DXVECTOR4* v) {
    float l = D3DXVec4Length(v);
    if (l == 0.0f) *out = D3DXVECTOR4(0, 0, 0, 0);
    else *out = D3DXVECTOR4(v->x / l, v->y / l, v->z / l, v->w / l);
    return out;
}

D3DXVECTOR4* WINAPI D3DXVec4Transform(D3DXVECTOR4* out, const D3DXVECTOR4* v, const D3DXMATRIX* m) {
    D3DXVECTOR4 r;
    r.x = v->x * m->_11 + v->y * m->_21 + v->z * m->_31 + v->w * m->_41;
    r.y = v->x * m->_12 + v->y * m->_22 + v->z * m->_32 + v->w * m->_42;
    r.z = v->x * m->_13 + v->y * m->_23 + v->z * m->_33 + v->w * m->_43;
    r.w = v->x * m->_14 + v->y * m->_24 + v->z * m->_34 + v->w * m->_44;
    *out = r;
    return out;
}

D3DXVECTOR4* WINAPI D3DXVec3Transform(D3DXVECTOR4* out, const D3DXVECTOR3* v, const D3DXMATRIX* m) {
    D3DXVECTOR4 in(v->x, v->y, v->z, 1.0f);
    return D3DXVec4Transform(out, &in, m);
}

// No guard against w == 0, exactly like D3DX.
D3DXVECTOR3* WINAPI D3DXVec3TransformCoord(D3DXVECTOR3* out, const D3DXVECTOR3* v, const D3DXMATRIX* m) {
    D3DXVECTOR4 r;
    D3DXVec3Transform(&r, v, m);
    *out = D3DXVECTOR3(r.x / r.w, r.y / r.w, r.z / r.w);
    return out;
}

D3DXVECTOR3* WINAPI D3DXVec3TransformNormal(D3DXVECTOR3* out, const D3DXVECTOR3* v, const D3DXMATRIX* m) {
    D3DXVECTOR3 r(v->x * m->_11 + v->y * m->_21 + v->z * m->_31, v->x * m->_12 + v->y * m->_22 + v->z * m->_32,
                  v->x * m->_13 + v->y * m->_23 + v->z * m->_33);
    *out = r;
    return out;
}

D3DXVECTOR2* WINAPI D3DXVec2TransformCoord(D3DXVECTOR2* out, const D3DXVECTOR2* v, const D3DXMATRIX* m) {
    float w = v->x * m->_14 + v->y * m->_24 + m->_44;
    D3DXVECTOR2 r((v->x * m->_11 + v->y * m->_21 + m->_41) / w, (v->x * m->_12 + v->y * m->_22 + m->_42) / w);
    *out = r;
    return out;
}

D3DXVECTOR3* WINAPI D3DXVec3Project(D3DXVECTOR3* out, const D3DXVECTOR3* v, const D3DVIEWPORT9* vp, const D3DXMATRIX* proj,
                                    const D3DXMATRIX* view, const D3DXMATRIX* world) {
    D3DXMATRIX m = ident();
    if (world) D3DXMatrixMultiply(&m, &m, world);
    if (view) D3DXMatrixMultiply(&m, &m, view);
    if (proj) D3DXMatrixMultiply(&m, &m, proj);
    D3DXVECTOR3 r;
    D3DXVec3TransformCoord(&r, v, &m);
    if (vp) {
        r.x = vp->X + (1.0f + r.x) * vp->Width / 2.0f;
        r.y = vp->Y + (1.0f - r.y) * vp->Height / 2.0f;
        r.z = vp->MinZ + r.z * (vp->MaxZ - vp->MinZ);
    }
    *out = r;
    return out;
}

// ---------------------------------------------------------------- planes, intersection
D3DXPLANE* WINAPI D3DXPlaneFromPoints(D3DXPLANE* out, const D3DXVECTOR3* a, const D3DXVECTOR3* b, const D3DXVECTOR3* c) {
    D3DXVECTOR3 e1 = *b - *a, e2 = *c - *a, n;
    D3DXVec3Cross(&n, &e1, &e2);
    D3DXVec3Normalize(&n, &n);
    *out = D3DXPLANE(n.x, n.y, n.z, -D3DXVec3Dot(&n, a));
    return out;
}

D3DXVECTOR3* WINAPI D3DXPlaneIntersectLine(D3DXVECTOR3* out, const D3DXPLANE* p, const D3DXVECTOR3* v1, const D3DXVECTOR3* v2) {
    D3DXVECTOR3 n(p->a, p->b, p->c), dir = *v2 - *v1;
    float dot = D3DXVec3Dot(&n, &dir);
    if (dot == 0.0f) return NULL;
    float t = (p->d + D3DXVec3Dot(&n, v1)) / dot;
    *out = *v1 - t * dir;
    return out;
}

// Hit = v0 + u*(v1-v0) + v*(v2-v0) = pos + dist*dir; only hits in front of the ray count.
BOOL WINAPI D3DXIntersectTri(const D3DXVECTOR3* v0, const D3DXVECTOR3* v1, const D3DXVECTOR3* v2, const D3DXVECTOR3* pos,
                             const D3DXVECTOR3* dir, FLOAT* pu, FLOAT* pv, FLOAT* pdist) {
    D3DXVECTOR3 e1 = *v1 - *v0, e2 = *v2 - *v0, p, q, t = *pos - *v0;
    D3DXVec3Cross(&p, dir, &e2);
    float det = D3DXVec3Dot(&e1, &p);
    if (det == 0.0f) return FALSE;
    float inv = 1.0f / det, u = D3DXVec3Dot(&t, &p) * inv;
    if (u < 0.0f || u > 1.0f) return FALSE;
    D3DXVec3Cross(&q, &t, &e1);
    float v = D3DXVec3Dot(dir, &q) * inv;
    if (v < 0.0f || u + v > 1.0f) return FALSE;
    float d = D3DXVec3Dot(&e2, &q) * inv;
    if (d < 0.0f) return FALSE;
    if (pu) *pu = u;
    if (pv) *pv = v;
    if (pdist) *pdist = d;
    return TRUE;
}
