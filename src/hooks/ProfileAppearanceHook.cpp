#include "../services/GeoPassService.hpp"
#include "../models/JsonModelUtils.hpp"
#include "../profile/Cosmetics.hpp"
#include "../ui/GeoBRVisuals.hpp"
#include "../ui/UIHelpers.hpp"
#include "../compat/LayoutGuard.hpp"
#include <Geode/modify/ProfilePage.hpp>
#include <cmath>
using namespace geode::prelude;
namespace {
void tintSurfaces(CCNode* root,ccColor3B color,int depth=0){
 if(!root||depth>12||root->getID()=="geobr-profile-background")return;
 auto size=root->getScaledContentSize();
 if(size.width>120&&size.height>16){
  if(auto patch=typeinfo_cast<extension::CCScale9Sprite*>(root))patch->setColor(color);
  else if(auto layer=typeinfo_cast<CCLayerColor*>(root))layer->setColor(color);
 }
 for(auto c:CCArrayExt<CCNode*>(root->getChildren()))tintSurfaces(c,color,depth+1);
}
// GD's profile square (about 440x290), never a full-screen node.
CCNode* mainPanel(CCNode* layer){
 auto win=CCDirector::sharedDirector()->getWinSize();
 CCNode* panel=nullptr;float best=1e9f;
 for(auto child:CCArrayExt<CCNode*>(layer->getChildren())){
  if(typeinfo_cast<CCMenu*>(child)||typeinfo_cast<CCLayer*>(child)||!child->isVisible())continue;
  auto size=child->getScaledContentSize();
  if(size.width<300||size.height<200||size.width>win.width*.86f||size.height>win.height*.97f)continue;
  float score=std::abs(size.width-440.f)+std::abs(size.height-290.f)-(typeinfo_cast<extension::CCScale9Sprite*>(child)?60.f:0.f);
  if(score<best){panel=child;best=score;}
 }
 return panel;
}
}

// GD profile inside the GDPS: GeoBR theme, title, styled name, badges, frame and
// the open animation (other players' style from geobr_native_profile). Member-free.
class $modify(GeoBRProfileAppearance,ProfilePage){
 struct Fields{geobr::CloudRequest request;Ref<CCNode> backdrop;Ref<CCLabelBMFont> nameLabel;std::string style="default";std::string shownFor;bool animated=false;int account=0;bool own=false;};
 static void onModify(auto& self){geobr::compat::markSafe(self);}
 bool init(int account,bool own){m_fields->account=account;m_fields->own=own;return ProfilePage::init(account,own);}
 CCLayer* mainLayer(){return geobr::compat::layoutMatches()?m_mainLayer:geobr::compat::alertMainLayer(this);}
 CCLabelBMFont* nameLabel(CCLayer* main){
  if(geobr::compat::layoutMatches()&&m_usernameLabel)return m_usernameLabel;
  if(m_fields->nameLabel&&m_fields->nameLabel->getParent())return m_fields->nameLabel;
  auto win=CCDirector::sharedDirector()->getWinSize();
  auto label=geobr::compat::topLabel(main,main->convertToNodeSpace({win.width/2.f,0}).x);m_fields->nameLabel=label;return label;
 }
 void applyCosmetic(matjson::Value const& profile){
  auto main=mainLayer();if(!main)return;auto user=nameLabel(main);
  if(!user||!user->getParent())return;auto parent=user->getParent();
  auto key=profile.dump(matjson::NO_INDENTATION);
  if(key==m_fields->shownFor&&parent->getChildByID("geobr-native-cosmetic")&&(!m_fields->backdrop||m_fields->backdrop->getParent()))return;
  m_fields->shownFor=key;
  for(auto id:{"geobr-native-cosmetic","geobr-native-name"})if(auto old=parent->getChildByID(id))old->removeFromParent();
  if(auto old=main->getChildByID("geobr-profile-frame"))old->removeFromParent();
  if(m_fields->backdrop){m_fields->backdrop->removeFromParent();m_fields->backdrop=nullptr;}
  auto style=geobr::jsonutil::stringOr(profile,"theme_slug","default");auto colors=geobr::visual::palette(style);m_fields->style=style;
  auto panel=mainPanel(main);auto list=geobr::compat::findDescendant<GJCommentListLayer>(main);
  if(style!="default"){
   if(panel){
    auto size=panel->getContentSize();float inset=6/std::max(.1f,panel->getScaleX());
    auto bg=geobr::visual::theme({size.width-inset*2,size.height-inset*2},style);bg->setPosition({inset,inset});bg->setID("geobr-profile-background");panel->addChild(bg,1);m_fields->backdrop=bg;
   }
   for(auto child:CCArrayExt<CCNode*>(main->getChildren())){
    if(child==panel)continue;
    if(auto p=typeinfo_cast<extension::CCScale9Sprite*>(child);p&&p->getScaledContentWidth()>150&&p->getScaledContentHeight()>25)p->setColor(colors.bottom);
   }
   if(list)tintSurfaces(list,colors.bottom);
   user->setColor(colors.accent);
  }
  bool styled=!geobr::jsonutil::stringOr(profile,"font_slug").empty()||!geobr::jsonutil::stringOr(profile,"name_color").empty()
   ||!geobr::jsonutil::stringOr(profile,"name_acc").empty()||!geobr::jsonutil::stringOr(profile,"name_deco").empty()||!geobr::jsonutil::stringOr(profile,"name_anim").empty();
  user->setVisible(!styled);
  if(styled){
   float scale=user->getScale()*user->getContentSize().height/32.f;
   auto name=geobr::style::name(profile,user->getString(),std::max(.3f,scale),260.f);
   name->setID("geobr-native-name");name->setPosition(user->getPosition());parent->addChild(name,15);
  }
  // Title and badges in one row where it covers nothing of GD's: between the icons and the comments, or above the name.
  auto title=geobr::jsonutil::stringOr(profile,"title_name");auto xp=std::max<int64_t>(0,geobr::jsonutil::integerOr(profile,"lifetime_xp"));title+=fmt::format(" | Nv. {}",int(std::sqrt(double(xp)/100))+1);
  auto label=geobr::ui::makeLabel(title,"goldFont.fnt",.5f,{255,255,255});label->limitLabelWidth(230,.5f,.3f);
  if(style!="default")label->setColor(colors.accent);
  auto badges=geobr::style::badges(profile,20.f);
  float w=label->getScaledContentWidth()+(badges->getContentWidth()>0?badges->getContentWidth()+8.f:0.f),h=22.f;
  auto row=CCNode::create();row->setID("geobr-native-cosmetic");row->setContentSize({w,h});row->setAnchorPoint({.5f,.5f});row->ignoreAnchorPointForPosition(false);
  label->setAnchorPoint({0,.5f});label->setPosition({0,h/2});row->addChild(label);
  if(badges->getContentWidth()>0){badges->setAnchorPoint({0,.5f});badges->setPosition({label->getScaledContentWidth()+8.f,h/2});row->addChild(badges);}
  parent->addChild(row,15);
  auto at=user->getPosition();
  std::vector<CCPoint> spots{at+CCPoint{0,-110},at+CCPoint{0,-106},at+CCPoint{0,-114},at+CCPoint{0,19},at+CCPoint{0,-17}};
  if(!geobr::ui::placeFree(row,main,spots))row->setPosition(spots[0]);
  auto frameSlug=geobr::jsonutil::stringOr(profile,"frame_slug");
  if(panel&&!frameSlug.empty()){
   auto box=panel->boundingBox();
   auto frame=geobr::style::frame(frameSlug,box.size,34.f);frame->setID("geobr-profile-frame");frame->setPosition({box.getMidX(),box.getMidY()});main->addChild(frame,50);
  }
  auto anim=geobr::jsonutil::stringOr(profile,"anim_slug");
  if(!anim.empty()&&!m_fields->animated){
   m_fields->animated=true;Ref<CCNode> target=main;
   main->runAction(CCSequence::create(CCDelayTime::create(.3f),CallFuncExt::create([target,anim]{geobr::style::playOpen(target,anim);}),nullptr));
  }
 }
 void setupCommentsBrowser(CCArray* comments){
  ProfilePage::setupCommentsBrowser(comments);if(m_fields->style=="default")return;
  if(auto main=mainLayer())if(auto list=geobr::compat::findDescendant<GJCommentListLayer>(main))tintSurfaces(list,geobr::visual::palette(m_fields->style).bottom);
 }
 void loadPageFromUserInfo(GJUserScore* score){
  ProfilePage::loadPageFromUserInfo(score);
  if(m_fields->own){auto profile=geobr::GeoPassService::get()->state().get("profile");if(profile)applyCosmetic(profile.unwrap());}
  int account=m_fields->account;if(account<=0)return;
  m_fields->request.rpc("geobr_native_profile",matjson::makeObject({{"p_account",account}}),[this](auto r){if(r.success&&r.value.isObject()&&r.value.contains("display_name"))applyCosmetic(r.value);});
 }
};
