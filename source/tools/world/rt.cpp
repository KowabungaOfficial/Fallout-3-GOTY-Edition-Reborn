// rt.cpp: rays through the game's world: models with their own trees, placed many times
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <cstdlib>
#include <unordered_set>
typedef float F;
struct V3 { F x,y,z; };
static inline V3 operator-(V3 a,V3 b){return{a.x-b.x,a.y-b.y,a.z-b.z};} static inline V3 operator+(V3 a,V3 b){return{a.x+b.x,a.y+b.y,a.z+b.z};} static inline V3 operator*(V3 a,F s){return{a.x*s,a.y*s,a.z*s};}
static inline V3 cross(V3 a,V3 b){return{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};} static inline F dot(V3 a,V3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
struct Box { V3 lo{1e30f,1e30f,1e30f},hi{-1e30f,-1e30f,-1e30f}; void add(V3 p){lo.x=std::min(lo.x,p.x);lo.y=std::min(lo.y,p.y);lo.z=std::min(lo.z,p.z);hi.x=std::max(hi.x,p.x);hi.y=std::max(hi.y,p.y);hi.z=std::max(hi.z,p.z);} void add(const Box&b){add(b.lo);add(b.hi);} F area()const{V3 d=hi-lo;return d.x<0?0:d.x*d.y+d.y*d.z+d.z*d.x;} };
struct Node { Box b; int l,n; };   // n>0: leaf, first l; n==0: children l, l+1
struct Tree { std::vector<Node> n; std::vector<int> o; };
static void build(Tree&t,const std::vector<Box>&B,int leaf){
    int N=B.size(); t.o.resize(N); for(int i=0;i<N;++i)t.o[i]=i; t.n.clear(); t.n.reserve(2*N/leaf+2); t.n.push_back({}); struct J{int n,a,b;}; std::vector<J> st{{0,0,N}};
    while(!st.empty()){ J j=st.back(); st.pop_back(); Box b,c; for(int i=j.a;i<j.b;++i){b.add(B[t.o[i]]);c.add((B[t.o[i]].lo+B[t.o[i]].hi)*0.5f);} t.n[j.n].b=b; int cnt=j.b-j.a;
        V3 e=c.hi-c.lo; int ax=e.x>e.y?(e.x>e.z?0:2):(e.y>e.z?1:2); F ex=(&e.x)[ax]; int mid=-1;
        if(cnt>leaf&&ex>1e-6f){ enum{K=16}; Box bb[K]; int bc[K]={}; F lo=(&c.lo.x)[ax],s=K/ex*0.9999f; auto bin=[&](int i){V3 m=(B[i].lo+B[i].hi)*0.5f;return std::min(K-1,std::max(0,(int)(((&m.x)[ax]-lo)*s)));};
            for(int i=j.a;i<j.b;++i){int k=bin(t.o[i]);bb[k].add(B[t.o[i]]);bc[k]++;} F ra[K];int rc[K];Box r;int c2=0;for(int k=K-1;k>0;--k){if(bc[k])r.add(bb[k]);c2+=bc[k];ra[k]=r.area();rc[k]=c2;}
            Box l;int c1=0;F best=1e38f;int bk=-1;for(int k=0;k<K-1;++k){if(bc[k])l.add(bb[k]);c1+=bc[k];if(!c1||!rc[k+1])continue;F q=l.area()*c1+ra[k+1]*rc[k+1];if(q<best){best=q;bk=k;}}
            if(bk>=0)mid=std::partition(t.o.begin()+j.a,t.o.begin()+j.b,[&](int i){return bin(i)<=bk;})-t.o.begin(); }
        else if(cnt>leaf*4) mid=(j.a+j.b)/2;
        if(mid<=j.a||mid>=j.b){t.n[j.n].l=j.a;t.n[j.n].n=cnt;continue;}
        int l=t.n.size(); t.n.push_back({});t.n.push_back({}); t.n[j.n].l=l;t.n[j.n].n=0; st.push_back({l,j.a,mid});st.push_back({l+1,mid,j.b}); } }
static inline bool hitbox(const Box&b,V3 o,V3 i,F tm){ F a=(b.lo.x-o.x)*i.x,c=(b.hi.x-o.x)*i.x,t0=std::min(a,c),t1=std::max(a,c); a=(b.lo.y-o.y)*i.y;c=(b.hi.y-o.y)*i.y;t0=std::max(t0,std::min(a,c));t1=std::min(t1,std::max(a,c)); a=(b.lo.z-o.z)*i.z;c=(b.hi.z-o.z)*i.z;t0=std::max(t0,std::min(a,c));t1=std::min(t1,std::max(a,c)); return t1>=std::max(t0,0.f)&&t0<=tm; }
struct Model { std::vector<V3> v; std::vector<int> t; Tree b; Box box; std::vector<std::pair<int,int>> e; };
struct Inst { int m; F a[12],i[12]; Box b; int mask; };
static std::vector<Model*> M; static std::vector<Inst> I; static Tree T;
static inline V3 xf(const F*a,V3 p){return{a[0]*p.x+a[1]*p.y+a[2]*p.z+a[3],a[4]*p.x+a[5]*p.y+a[6]*p.z+a[7],a[8]*p.x+a[9]*p.y+a[10]*p.z+a[11]};}
static inline V3 xd(const F*a,V3 p){return{a[0]*p.x+a[1]*p.y+a[2]*p.z,a[4]*p.x+a[5]*p.y+a[6]*p.z,a[8]*p.x+a[9]*p.y+a[10]*p.z};}
static inline V3 inv(V3 d){ auto f=[](F x){return fabsf(x)<1e-20f?(x<0?-1e20f:1e20f):1/x;}; return{f(d.x),f(d.y),f(d.z)}; }
template<class H> static void raymodel(const Model&m,V3 o,V3 d,F&tm,H h){ V3 iv=inv(d); int st[64],sp=0; if(m.b.n.empty())return; st[sp++]=0;
    while(sp){ const Node&n=m.b.n[st[--sp]]; if(!hitbox(n.b,o,iv,tm))continue; if(!n.n){if(sp<62){st[sp++]=n.l;st[sp++]=n.l+1;}continue;}
        for(int k=n.l;k<n.l+n.n;++k){int q=m.b.o[k];V3 a=m.v[m.t[3*q]],e1=m.v[m.t[3*q+1]]-a,e2=m.v[m.t[3*q+2]]-a,p=cross(d,e2);F de=dot(e1,p);if(fabsf(de)<1e-12f)continue;F id=1/de;V3 s=o-a;F u=dot(s,p)*id;if(u<-1e-5f||u>1.00001f)continue;V3 r=cross(s,e1);F v=dot(d,r)*id;if(v<-1e-5f||u+v>1.00001f)continue;F t=dot(e2,r)*id;if(t>=0&&t<=tm)h(t,q,de>0);} } }
template<class H> static void rayscene(V3 o,V3 d,F&tm,int ex,int mask,H h){ V3 iv=inv(d); int st[96],sp=0; if(T.n.empty())return; st[sp++]=0;
    while(sp){ const Node&n=T.n[st[--sp]]; if(!hitbox(n.b,o,iv,tm))continue; if(!n.n){if(sp<94){st[sp++]=n.l;st[sp++]=n.l+1;}continue;}
        for(int k=n.l;k<n.l+n.n;++k){int q=T.o[k];const Inst&i=I[q];if(q==ex||!(i.mask&mask)||!hitbox(i.b,o,iv,tm))continue; raymodel(*M[i.m],xf(i.i,o),xd(i.i,d),tm,[&](F t,int tr,bool fr){h(t,q,tr,fr);});} } }
extern "C" {
int add_model(const F*v,int nv,const int*t,int nt){ Model*m=new Model; m->v.assign((V3*)v,(V3*)v+nv); m->t.assign(t,t+3*nt); std::vector<Box> B(nt); for(int i=0;i<nt;++i){for(int k=0;k<3;++k)B[i].add(m->v[t[3*i+k]]);m->box.add(B[i]);} if(nt)build(m->b,B,4); M.push_back(m); return M.size()-1; }
void model_box(int m,F*o){ memcpy(o,&M[m]->box,24); }
void clear(){ I.clear(); T=Tree(); }
void clear_models(int from){ while((int)M.size()>from){delete M.back();M.pop_back();} }
int add_inst(int m,const F*a,int mask){ Inst i; i.m=m; i.mask=mask; memcpy(i.a,a,48); F d=a[0]*(a[5]*a[10]-a[6]*a[9])-a[1]*(a[4]*a[10]-a[6]*a[8])+a[2]*(a[4]*a[9]-a[5]*a[8]); F s=1/d; F*q=i.i;
    q[0]=(a[5]*a[10]-a[6]*a[9])*s;q[1]=(a[2]*a[9]-a[1]*a[10])*s;q[2]=(a[1]*a[6]-a[2]*a[5])*s;q[4]=(a[6]*a[8]-a[4]*a[10])*s;q[5]=(a[0]*a[10]-a[2]*a[8])*s;q[6]=(a[2]*a[4]-a[0]*a[6])*s;q[8]=(a[4]*a[9]-a[5]*a[8])*s;q[9]=(a[1]*a[8]-a[0]*a[9])*s;q[10]=(a[0]*a[5]-a[1]*a[4])*s;
    for(int r=0;r<3;++r)q[4*r+3]=-(q[4*r]*a[3]+q[4*r+1]*a[7]+q[4*r+2]*a[11]);
    const Model&mo=*M[m]; if(mo.t.size()<3000) for(V3 p:mo.v)i.b.add(xf(a,p)); else for(int k=0;k<8;++k)i.b.add(xf(a,{k&1?mo.box.hi.x:mo.box.lo.x,k&2?mo.box.hi.y:mo.box.lo.y,k&4?mo.box.hi.z:mo.box.lo.z}));
    I.push_back(i); return I.size()-1; }
void commit(){ std::vector<Box> B(I.size()); for(size_t k=0;k<I.size();++k)B[k]=I[k].b; if(!B.empty())build(T,B,2); }
void inst_box(int i,F*o){ memcpy(o,&I[i].b,24); }
void set_mask(int i,int m){ I[i].mask=m; }
// closest hit of each ray; ex: an instance to leave out for each (or null)
void closest(const F*o,const F*d,const F*tm,const int*ex,int mask,int n,F*ot,int*oi,int*otr,int*of){ for(int k=0;k<n;++k){F t=tm[k];int bi=-1,bt=-1,bf=0; rayscene(((V3*)o)[k],((V3*)d)[k],t,ex?ex[k]:-1,mask,[&](F h,int i,int tr,bool fr){t=h;bi=i;bt=tr;bf=fr;}); ot[k]=t;oi[k]=bi;if(otr)otr[k]=bt;if(of)of[k]=bf;} }
// every instance a ray goes through; pairs (ray, instance)
int allhits(const F*o,const F*d,const F*tm,const int*ex,int mask,int n,int*pr,F*pt,int*pf,int max){ int c=0; for(int k=0;k<n;++k){F t=tm[k]; rayscene(((V3*)o)[k],((V3*)d)[k],t,ex?ex[k]:-1,mask,[&](F h,int i,int tr,bool fr){ if(c<max){pr[2*c]=k;pr[2*c+1]=i;pt[c]=h;pf[c]=fr;++c;} });} return c; }
static void edges(Model&m){ if(!m.e.empty()||m.t.empty())return; std::vector<std::pair<int,int>> e; e.reserve(m.t.size()); for(size_t k=0;k<m.t.size();k+=3)for(int j=0;j<3;++j){int a=m.t[k+j],b=m.t[k+(j+1)%3];e.push_back({std::min(a,b),std::max(a,b)});} std::sort(e.begin(),e.end());e.erase(std::unique(e.begin(),e.end()),e.end());m.e.swap(e); }
// what touches an instance: its edges through others, others' edges through it, and what is no further than tol from its vertices up, down and sideways
int contacts(int k,F tol,int mask,int*out,int max){ const Inst&in=I[k]; Model&m=*M[in.m]; edges(m); std::vector<int> r; auto add=[&](int i){ for(int x:r)if(x==i)return; r.push_back(i); };
    size_t step=std::max<size_t>(1,m.e.size()/6000); for(size_t q=0;q<m.e.size()&&(int)r.size()<max;q+=step){ V3 a=xf(in.a,m.v[m.e[q].first]),b=xf(in.a,m.v[m.e[q].second]); F t=1; rayscene(a,b-a,t,k,mask,[&](F,int i,int,bool){add(i);}); }
    size_t vs=std::max<size_t>(1,m.v.size()/800); static const V3 D[6]={{0,0,-1},{0,0,1},{1,0,0},{-1,0,0},{0,1,0},{0,-1,0}};
    if(tol>0)for(size_t q=0;q<m.v.size()&&(int)r.size()<max;q+=vs){V3 a=xf(in.a,m.v[q]);for(auto&d:D){F t=tol;rayscene(a,d,t,k,mask,[&](F,int i,int,bool){add(i);});}}
    // the other way round
    Box b=in.b; b.lo=b.lo-V3{tol,tol,tol}; b.hi=b.hi+V3{tol,tol,tol}; int st[96],sp=0; st[sp++]=0; std::vector<int> near;
    while(sp){const Node&n=T.n[st[--sp]];if(n.b.lo.x>b.hi.x||n.b.hi.x<b.lo.x||n.b.lo.y>b.hi.y||n.b.hi.y<b.lo.y||n.b.lo.z>b.hi.z||n.b.hi.z<b.lo.z)continue;if(!n.n){st[sp++]=n.l;st[sp++]=n.l+1;continue;}for(int q=n.l;q<n.l+n.n;++q){int i=T.o[q];const Box&c=I[i].b;if(i!=k&&(I[i].mask&mask)&&!(c.lo.x>b.hi.x||c.hi.x<b.lo.x||c.lo.y>b.hi.y||c.hi.y<b.lo.y||c.lo.z>b.hi.z||c.hi.z<b.lo.z))near.push_back(i);}}
    for(int i:near){ bool have=false; for(int x:r)if(x==i)have=true; if(have||(int)r.size()>=max)continue; const Inst&o=I[i]; Model&n=*M[o.m]; edges(n); size_t s2=std::max<size_t>(1,n.e.size()/60000); bool hit=false;
        for(size_t q=0;q<n.e.size()&&!hit;q+=s2){ V3 a=xf(o.a,n.v[n.e[q].first]),c=xf(o.a,n.v[n.e[q].second]); if((a.x<b.lo.x&&c.x<b.lo.x)||(a.x>b.hi.x&&c.x>b.hi.x)||(a.y<b.lo.y&&c.y<b.lo.y)||(a.y>b.hi.y&&c.y>b.hi.y)||(a.z<b.lo.z&&c.z<b.lo.z)||(a.z>b.hi.z&&c.z>b.hi.z))continue; F t=1; raymodel(m,xf(in.i,a),xd(in.i,c-a),t,[&](F,int,bool){hit=true;}); }
        if(!hit&&tol>0){ size_t s3=std::max<size_t>(1,n.v.size()/20000); for(size_t q=0;q<n.v.size()&&!hit;q+=s3){V3 a=xf(o.a,n.v[q]);if(a.x<b.lo.x||a.x>b.hi.x||a.y<b.lo.y||a.y>b.hi.y||a.z<b.lo.z||a.z>b.hi.z)continue;for(auto&d:D){F t=tol;raymodel(m,xf(in.i,a),xd(in.i,d),t,[&](F,int,bool){hit=true;});if(hit)break;}} }
        if(hit)r.push_back(i); }
    int c=std::min<int>(r.size(),max); for(int i=0;i<c;++i)out[i]=r[i]; return c; }
// how far an instance is above what lies under it: rays down from its vertices and triangle centers; the least gap and what is there. Rays that start inside something count as 0 only through contacts().
F below(int k,F far,const int*skip,int ns,int mask,int*who){ const Inst&in=I[k]; const Model&m=*M[in.m]; F best=far; *who=-1; std::unordered_set<int> S(skip,skip+ns); size_t vs=std::max<size_t>(1,m.v.size()/3000);
    for(size_t q=0;q<m.v.size();q+=vs){V3 a=xf(in.a,m.v[q]);F t=best;rayscene(a,{0,0,-1},t,k,mask,[&](F h,int i,int,bool){if(h<best&&!S.count(i)){best=h;*who=i;}});}
    size_t ts=std::max<size_t>(3,m.t.size()/3/3000*3); for(size_t q=0;q+2<m.t.size();q+=ts){V3 a=xf(in.a,(m.v[m.t[q]]+m.v[m.t[q+1]]+m.v[m.t[q+2]])*(1/3.f));F t=best;rayscene(a,{0,0,-1},t,k,mask,[&](F h,int i,int,bool){if(h<best&&!S.count(i)){best=h;*who=i;}});}
    // the other way: corners of what is below, up to the thing
    Box b=in.b; int st[96],sp=0; st[sp++]=0; F lo=b.lo.z-far;
    while(sp){const Node&n=T.n[st[--sp]];if(n.b.lo.x>b.hi.x||n.b.hi.x<b.lo.x||n.b.lo.y>b.hi.y||n.b.hi.y<b.lo.y||n.b.lo.z>b.hi.z||n.b.hi.z<lo)continue;if(!n.n){st[sp++]=n.l;st[sp++]=n.l+1;continue;}
        for(int q=n.l;q<n.l+n.n;++q){int i=T.o[q];const Inst&o=I[i];if(i==k||!(o.mask&mask)||S.count(i))continue;if(o.b.lo.x>b.hi.x||o.b.hi.x<b.lo.x||o.b.lo.y>b.hi.y||o.b.hi.y<b.lo.y||o.b.lo.z>b.hi.z||o.b.hi.z<b.lo.z-best)continue; const Model&om=*M[o.m]; size_t s3=std::max<size_t>(1,om.v.size()/20000);
            for(size_t v=0;v<om.v.size();v+=s3){V3 a=xf(o.a,om.v[v]);if(a.x<b.lo.x||a.x>b.hi.x||a.y<b.lo.y||a.y>b.hi.y||a.z>b.hi.z||a.z<b.lo.z-best)continue;F t=best;raymodel(m,xf(in.i,a),xd(in.i,V3{0,0,1}),t,[&](F h,int,bool){if(h<best){best=h;*who=i;}});}}}
    return best; }
}
