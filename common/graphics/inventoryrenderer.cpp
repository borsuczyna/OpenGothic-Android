#include "inventoryrenderer.h"

#include <algorithm>
#include <cmath>

#include "world/objects/item.h"
#include "graphics/mesh/protomesh.h"

#include "shaders.h"

using namespace Tempest;

InventoryRenderer::InventoryRenderer()
  :visual(scene,std::pair<Vec3,Vec3>()),itmGroup(visual) {
  Tempest::Matrix4x4 p, mv, shMv[Resources::ShadowLayers];
  p.identity();
  mv.identity();
  mv.scale(0.8f,1.f,1.f);
  scene.setViewProject(mv,p,0,1,shMv);
  }

void InventoryRenderer::draw(Tempest::Encoder<CommandBuffer>& cmd) {
  Tempest::Matrix4x4 mv = Tempest::Matrix4x4::mkIdentity();
  mv.translate(0, 0, 0.5f);
  mv.scale(0.8f,1.f,1.f);

  auto& pso = Shaders::inst().inventory;
  bool  scissored = false;
  for(auto& i:items) {
    cmd.setViewport(i.x,i.y,i.w,i.h);
    if(i.clipped) {
      cmd.setScissor(i.clip);
      scissored = true;
      } else
    if(scissored) {
      cmd.setScissor(0,0,16384,16384);
      scissored = false;
      }
    for(size_t r=0;r<i.mesh.nodesCount();++r) {
      auto  n = i.mesh.node(r);
      auto& m = n.material();

      if(auto s = n.mesh()) {
        auto sl = n.meshSlice();
        auto p  = mv;
        p.scale(1, 1, 0.25f);

        p.mul(n.position());
        p.mul(i.viewMat);

        cmd.setBinding(0, *m.tex);
        cmd.setPushData(p);
        cmd.setPipeline(pso);
        cmd.draw(s->vbo, s->ibo, sl.first, sl.second);
        }
      }
    }
  }

void InventoryRenderer::reset(bool full) {
  items.clear();
  }

void InventoryRenderer::drawItem(int x, int y, int w, int h, const ::Item& item, const Tempest::Rect* clip) {
  auto& itData = item.handle();
  if(auto mesh = Resources::loadMesh(itData.visual)) {
    auto     bbox = mesh->bbox();
    float    sz   = (bbox[1]-bbox[0]).length();
    auto     mv   = (bbox[1]+bbox[0])*0.5f;
    ItmFlags flg  = ItmFlags(item.mainFlag());

    mv = Vec3(mv.x,mv.y,mv.z);

    sz = 2.f/sz;
    if(sz>0.1f)
      sz=0.1f;

    Tempest::Matrix4x4 mat;
    mat.identity();

    float rotx = float(itData.inv_rot_x);
    float roty = float(itData.inv_rot_y);
    float rotz = float(itData.inv_rot_z);

    if(flg&(ITM_CAT_NF | ITM_CAT_FF | ITM_CAT_MUN)) {
      static const float invX = -45;
      static const float invY = 0;
      static const float invZ = 90;
      mat.rotateOX(invX+rotx);
      mat.rotateOZ(invZ+rotz);
      mat.rotateOY(invY+roty);
      }
    else if(flg&ITM_CAT_ARMOR) {
      // The original (oCItem::RotateForInventory) turns an armor only by the angles of its script, around the axes X, Y and Z
      // of the world one after another. The armors lie on the back in their meshes, the ones of CoM have INV_ROTX -90 to stand.
      // The camera looks along Z with Y up, on the screen Y goes down.
      // One without angles (all of Gothic 1 and 2) would be seen from the edge: it gets the same -90, unless its mesh stands.
      const Vec3 size = bbox[1]-bbox[0];
      if(rotx==0 && roty==0 && rotz==0 && size.y<std::max(size.x,size.z))
        rotx = -90;
      const float rad = float(M_PI)/180.f;
      const float cx = std::cos(rotx*rad), sx = std::sin(rotx*rad);
      const float cy = std::cos(roty*rad), sy = std::sin(roty*rad);
      const float cz = std::cos(rotz*rad), sn = std::sin(rotz*rad);
      for(int i=0; i<3; ++i) {
        Vec3 v(i==0 ? 1.f : 0.f, i==1 ? 1.f : 0.f, i==2 ? 1.f : 0.f);
        v = Vec3(v.x, v.y*cx-v.z*sx, v.y*sx+v.z*cx);
        v = Vec3(v.x*cy+v.z*sy, v.y, v.z*cy-v.x*sy);
        v = Vec3(v.x*cz-v.y*sn, v.x*sn+v.y*cz, v.z);
        // the rows X and Z are swapped, the loop below swaps them back
        mat.set(i,0, v.z);
        mat.set(i,1,-v.y);
        mat.set(i,2, v.x);
        }
      }
    else if(flg&ITM_CAT_RUNE) {
      static const float invX = 90;
      static const float invY = 0;
      static const float invZ = 90;
      mat.rotateOX(invX+rotx);
      mat.rotateOZ(invZ+rotz);
      mat.rotateOY(invY+roty);
      }
    else if((flg&ITM_CAT_MAGIC) || (ItmFlags(itData.flags)&ITM_RING)) {
      static const float invX = 200;
      static const float invY = 0;
      static const float invZ = 90;
      mat.rotateOX(invX+rotx);
      mat.rotateOZ(invZ+rotz);
      mat.rotateOY(invY+roty);
      }
    else if(flg&ITM_CAT_POTION) {
      static const float invX = 180;
      static const float invY = 0;
      static const float invZ = 0;
      mat.rotateOX(invX+rotx);
      mat.rotateOZ(invZ+rotz);
      mat.rotateOY(invY+roty);
      }
    else if(flg&ITM_CAT_FOOD) {
      static const float invX = 180;
      static const float invY = 0;
      static const float invZ = 45;
      mat.rotateOX(invX+rotx);
      mat.rotateOZ(invZ+rotz);
      mat.rotateOY(invY+roty);
      }
    else if(flg&ITM_CAT_DOCS) {
      static const float invX = 180;
      static const float invY = 90;
      static const float invZ = -90;
      mat.rotateOX(invX);
      mat.rotateOZ(invZ);
      mat.rotateOY(invY);
      }
    else if(flg&ITM_CAT_NONE) {
      static float invXa = 135;
      static float invYa = 90;
      static float invZa = 45;
      //invXa++;
      mat.rotateOX(invXa-rotx);
      mat.rotateOZ(invZa-rotz);
      mat.rotateOY(invYa-roty);
      } else {
      static const float invX = 180;
      static const float invY = -90;
      static const float invZ = -90;
      mat.rotateOX(invX+rotx);
      mat.rotateOZ(invZ+rotz);
      mat.rotateOY(invY+roty);
      }

    for(int i=0; i<3; ++i){
      auto trX = mat.at(i,0);
      auto trY = mat.at(i,2);
      mat.set(i,0,trY);
      mat.set(i,2,trX);
      }
    mat.scale(sz);
    mat.translate(-mv);

    Itm itm;
    itm.mesh = MeshObjects::Mesh(itmGroup,*mesh,itData.material,0,itData.material,false);
    itm.mesh.setObjMatrix(Matrix4x4::mkIdentity());
    itm.viewMat = mat;
    itm.x    = x;
    itm.y    = y;
    itm.w    = w;
    itm.h    = h;
    if(clip!=nullptr) {
      itm.clipped = true;
      itm.clip    = *clip;
      }
    items.push_back(std::move(itm));
    }
  }
