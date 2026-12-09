// OStim NG mod API, as OStimVN uses it: the Thread interface (V1) and the Scene interface (V1).
// Declared here from OStim NG's ModAPI headers (skse/src/ModAPI/OstimNG-API-Thread.h, OstimNG-API-Scene.h;
// OStim NG is GPL-3). The virtual function ORDER is the ABI: keep it identical to OStim's headers, including
// the functions OStimVN never calls. Checked against OStim NG source of 2026-11-27 (installed: 7.5.2a).
#pragma once

#include <cstdint>

namespace OStimAPI
{
	using f32 = float;

	namespace Thread
	{
		enum class InterfaceVersion : std::uint8_t { V1 };
		enum class APIResult : std::uint8_t { OK, Invalid, Failed };
		enum class ThreadEvent : std::uint8_t { ThreadStarted, ThreadEnded, NodeChanged, ControlInput };
		enum class Controls : std::uint8_t { Up, Down, Left, Right, Toggle, Yes, No, Menu, KEY_HIDE, AlignMenu, SearchMenu };

		struct KeyData
		{
			std::int32_t keyUp, keyDown, keyLeft, keyRight, keyYes, keyEnd, keyToggle, keySearch, keyAlignment,
				keySceneStart, keyNpcSceneStart, keySpeedUp, keySpeedDown, keyPullOut, keyAutoMode, keyFreeCam, keyHideUI;
		};

		using ThreadEventCallback = void (*)(ThreadEvent a_type, std::uint32_t a_threadID, void* a_user);
		using ControlEventCallback = void (*)(Controls a_control, std::uint32_t a_threadID, void* a_user);

		struct ActorData
		{
			std::uint32_t formID;
			f32           excitement;   // 0..100
			bool          isFemale;
			bool          hasSchlong;
			std::int32_t  timesClimaxed;
		};

		// pointers are valid until the next GetNavigationOptions call
		struct NavigationData
		{
			const char* sceneId;
			const char* destinationId;
			const char* icon;
			const char* description;
			const char* border;
			bool        isTransition;
		};

		struct ActorAlignmentData
		{
			f32 offsetX, offsetY, offsetZ, scale, rotation, sosBend;
		};

		struct SceneSearchResult
		{
			const char*   sceneId;
			const char*   name;
			std::uint32_t actorCount;
		};

		struct OptionsMenuItem
		{
			const char* id;
			const char* title;
			const char* icon;
			const char* border;
			const char* description;
		};

		class IThreadInterface
		{
		public:
			virtual std::uint32_t GetPlayerThreadID() noexcept = 0;   // OStim: always 0 (the player thread's id)
			virtual bool          IsThreadValid(std::uint32_t a_thread) noexcept = 0;
			virtual const char*   GetCurrentSceneID(std::uint32_t a_thread) noexcept = 0;
			virtual std::uint32_t GetActorCount(std::uint32_t a_thread) noexcept = 0;
			virtual std::uint32_t GetActors(std::uint32_t a_thread, ActorData* a_buf, std::uint32_t a_size) noexcept = 0;
			virtual std::uint32_t GetNavigationCount(std::uint32_t a_thread) noexcept = 0;
			virtual std::uint32_t GetNavigationOptions(std::uint32_t a_thread, NavigationData* a_buf, std::uint32_t a_size) noexcept = 0;
			virtual APIResult     NavigateToScene(std::uint32_t a_thread, const char* a_sceneID) noexcept = 0;
			virtual bool          IsTransition(std::uint32_t a_thread) noexcept = 0;
			virtual bool          IsInSequence(std::uint32_t a_thread) noexcept = 0;
			virtual bool          IsAutoMode(std::uint32_t a_thread) noexcept = 0;
			virtual bool          IsPlayerControlDisabled(std::uint32_t a_thread) noexcept = 0;
			virtual void          RegisterEventCallback(ThreadEventCallback a_cb, void* a_user) noexcept = 0;
			virtual void          UnregisterEventCallback(ThreadEventCallback a_cb) noexcept = 0;
			virtual void          RegisterControlCallback(ControlEventCallback a_cb, void* a_user) noexcept = 0;
			virtual void          UnregisterControlCallback(ControlEventCallback a_cb) noexcept = 0;
			virtual void          SetExternalUIEnabled(bool a_enabled) noexcept = 0;
			virtual void          GetKeyData(KeyData* a_out) noexcept = 0;
			// navigation
			virtual const char*  GetCurrentNodeName(std::uint32_t a_thread) noexcept = 0;
			virtual std::int32_t GetCurrentSpeed(std::uint32_t a_thread) noexcept = 0;
			virtual std::int32_t GetMaxSpeed(std::uint32_t a_thread) noexcept = 0;
			virtual APIResult    SetSpeed(std::uint32_t a_thread, std::int32_t a_speed) noexcept = 0;
			// alignment
			virtual bool      GetActorAlignment(std::uint32_t a_thread, std::uint32_t a_actorIndex, ActorAlignmentData* a_out) noexcept = 0;
			virtual APIResult SetActorAlignment(std::uint32_t a_thread, std::uint32_t a_actorIndex, const ActorAlignmentData* a_data) noexcept = 0;
			// search
			virtual std::uint32_t SearchScenes(const char* a_query, SceneSearchResult* a_buf, std::uint32_t a_size) noexcept = 0;
			virtual bool          GetSceneInfo(const char* a_sceneID, SceneSearchResult* a_out) noexcept = 0;
			virtual APIResult     NavigateToSearchResult(std::uint32_t a_thread, const char* a_sceneID) noexcept = 0;
			// options menu
			virtual void          RebuildOptionsTree() noexcept = 0;
			virtual std::uint32_t GetOptionsItemCount() noexcept = 0;
			virtual std::uint32_t GetOptionsItems(OptionsMenuItem* a_buf, std::uint32_t a_size) noexcept = 0;
			virtual bool          SelectOptionsItem(std::int32_t a_index) noexcept = 0;
			virtual bool          IsOptionsAtRoot() noexcept = 0;
			// actor management
			virtual bool         IsActorInAnyThread(std::uint32_t a_actorFormID) noexcept = 0;
			virtual bool         HasCompatibleNode(std::uint32_t a_thread, const std::uint32_t* a_actors, std::uint32_t a_count) noexcept = 0;
			virtual std::int32_t MigrateThread(std::uint32_t a_thread, const std::uint32_t* a_actors, std::uint32_t a_count,
				void (*a_onComplete)(std::int32_t a_newThread, void* a_ctx), void* a_ctx, int a_startDelayMs) noexcept = 0;
			virtual bool         IsUnrestrictedNavigation() noexcept = 0;
			virtual bool         IsIntendedSexOnly() noexcept = 0;
			virtual std::int32_t GetActorPosition(std::uint32_t a_thread, std::uint32_t a_actorFormID) noexcept = 0;
		};

		using RequestFn = IThreadInterface* (*)(InterfaceVersion a_version, const char* a_plugin, REL::Version a_pluginVersion);
	}

	namespace Scene
	{
		enum class InterfaceVersion : std::uint8_t { V1 };
		enum class APIResult : std::uint8_t { OK, Invalid, Failed };

		class ISceneInterface
		{
		public:
			virtual APIResult StartScene(const char* a_plugin, RE::TESObjectREFR* a_furniture, const char* a_start, RE::Actor* a_actors[256], std::uint32_t* a_thread) noexcept = 0;
			virtual APIResult StartCoupleScene(const char* a_plugin, RE::TESObjectREFR* a_furniture, const char* a_start, RE::Actor* a_dom, RE::Actor* a_sub, std::uint32_t* a_thread) noexcept = 0;
			virtual APIResult StartThreesomeScene(const char* a_plugin, RE::TESObjectREFR* a_furniture, const char* a_start, RE::Actor* a_1, RE::Actor* a_2, RE::Actor* a_3, std::uint32_t* a_thread) noexcept = 0;
			virtual APIResult StartFoursomeScene(const char* a_plugin, RE::TESObjectREFR* a_furniture, const char* a_start, RE::Actor* a_1, RE::Actor* a_2, RE::Actor* a_3, RE::Actor* a_4, std::uint32_t* a_thread) noexcept = 0;
			virtual APIResult StopScene(const char* a_plugin, std::uint32_t a_thread) noexcept = 0;
			virtual APIResult SetAutoMode(const char* a_plugin, std::uint32_t a_thread, bool a_auto) noexcept = 0;
			virtual APIResult TryGetAutoMode(const char* a_plugin, std::uint32_t a_thread, bool* a_auto) noexcept = 0;
		};

		using RequestFn = ISceneInterface* (*)(InterfaceVersion a_version, const char* a_plugin, REL::Version a_pluginVersion);
	}

	// OStim's plugin interface (the "interface map", exported as requestInterfaceMap since 0x07050013): only the
	// "Threads" interface's thread builder, to ask OStim whether actors in a given order fulfil a scene
	// (ThreadBuilder::setStartingNodeSafe, ABI 0x07050010: OStim's own Node::fulfilledBy, actor types, sexes as its
	// settings say, actor requirements). From skse/src/PluginInterface/{PluginInterface,InterfaceMap}.h and
	// Threading/{ThreadInterface,ThreadBuilder}.h: the virtual functions in the same order, with the same overloads (MSVC
	// lays overloads out by their declaration), pointer types opaque.
	namespace Plugin
	{
		class Node;
		class ThreadActor;
		class ThreadActorVisitor;

		class FurnitureType
		{
		public:
			virtual const char* getID() = 0;
		};

		class Thread
		{
		public:
			virtual std::int32_t getThreadID() = 0;
			virtual bool isPlayerThread() = 0;
			virtual std::uint32_t getActorCount() = 0;
			virtual ThreadActor* getActor(std::uint32_t a_position) = 0;
			virtual void forEachThreadActor(ThreadActorVisitor* a_visitor) = 0;
			virtual Node* getCurrentNode() = 0;
			// ABI version 3, PluginInterface/Threading/Thread.h
			virtual FurnitureType* getFurnitureType() = 0;
		};
		class ThreadEventListener;
		class ThreadActorEventListener;

		class PluginInterface
		{
		public:
			PluginInterface() {}
			virtual ~PluginInterface() {}
			virtual std::uint32_t getVersion() = 0;
		};

		class InterfaceMap
		{
		public:
			virtual PluginInterface* queryInterface(const char* a_name) = 0;
			virtual bool             addInterface(const char* a_name, PluginInterface* a_interface) = 0;
			virtual PluginInterface* removeInterface(const char* a_name) = 0;
		};
		using RequestMapFn = InterfaceMap* (*)();

		class ThreadBuilder
		{
		public:
			// --- ABI version 2 ---
			virtual void         setDominantActors(std::uint32_t a_count, void** a_actors) = 0;
			virtual void         setFurniture(void* a_furniture) = 0;
			virtual void         setDuration(std::int32_t a_duration) = 0;
			virtual void         setStartingNode(Node* a_node) = 0;
			virtual void         setStartingNode(const char* a_node) = 0;
			virtual void         addStartingNode(Node* a_node, std::int32_t a_duration, bool a_navigateTo) = 0;
			virtual void         addStartingNode(const char* a_node, std::int32_t a_duration, bool a_navigateTo) = 0;
			virtual void         setStartingSequence(const char* a_sequence) = 0;
			virtual void         concatStartingSequence(const char* a_sequence, bool a_navigateTo) = 0;
			virtual void         endAfterSequence() = 0;
			virtual void         undressActors() = 0;
			virtual void         noAutoMode() = 0;
			virtual void         noPlayerControl() = 0;
			virtual void         noUndressing() = 0;
			virtual void         noFurniture() = 0;
			virtual void         setMetadataCSV(const char* a_metadata) = 0;
			virtual std::int32_t start() = 0;
			virtual void         cancel() = 0;
			// --- ABI version 0x07050010 ---
			virtual bool setStartingNodeSafe(Node* a_node) = 0;
			virtual bool setStartingNodeSafe(const char* a_node) = 0;
			virtual bool addStartingNodeSafe(Node* a_node, std::int32_t a_duration, bool a_navigateTo) = 0;
			virtual bool addStartingNodeSafe(const char* a_node, std::int32_t a_duration, bool a_navigateTo) = 0;
		};

		class ThreadInterface : public PluginInterface
		{
		public:
			static constexpr const char* NAME = "Threads";
			// --- ABI version 1 ---
			virtual Thread* getThread(std::int32_t a_threadID) = 0;
			virtual void    registerThreadStartListener(ThreadEventListener* a_listener) = 0;
			virtual void    registerSpeedChangedListener(ThreadEventListener* a_listener) = 0;
			virtual void    registerNodeChangedListener(ThreadEventListener* a_listener) = 0;
			virtual void    registerClimaxListener(ThreadActorEventListener* a_listener) = 0;
			virtual void    registerThreadStopListener(ThreadEventListener* a_listener) = 0;
			// --- ABI version 2 ---
			virtual ThreadBuilder* createThreadBuilder(std::uint32_t a_count, void** a_actors) = 0;
			// --- ABI version 3 ---
			virtual ThreadActor* getActor(void* a_gameActor) = 0;
		};
		constexpr std::uint32_t kSafeStartVersion = 0x07050010;   // REL::Version{ 7, 5, 1, 0 }.pack(): setStartingNodeSafe
	}
}
