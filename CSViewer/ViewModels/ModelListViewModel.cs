using ReactiveUI;
using System.Collections.ObjectModel;
using System.Windows.Input;

namespace MdlViewer.ViewModels;

public record ModelVisibleMsg(int Id, bool Visible);
public record ModelZoomToMsg(int Id);
public record ModelRemoveMsg(int Id);

internal class ModelNode
{
    private bool _visible = true;

    public int Id { get; }
    public string Name { get; }
    public ICommand ZoomToCommand { get; }
    public ICommand RemoveCommand { get; }
    public bool Visible { 
        get { return _visible; }
        set {
            _visible = value;
            MessageBus.Current.SendMessage(new ModelVisibleMsg(Id, _visible));
        }
    }

    public ObservableCollection<ModelNode>? SubNodes { get; }

    public ModelNode(int id, string title, System.Action<ModelNode> remove)
    { 
        this.Id = id;
        this.Name = title; 
        ZoomToCommand = ReactiveCommand.Create(() => MessageBus.Current.SendMessage(new ModelZoomToMsg(Id)));
        RemoveCommand = ReactiveCommand.Create(() => remove(this));
    }
}

internal class ModelListViewModel : ViewModelBase
{
    public ObservableCollection<ModelNode> Nodes { get; }

    public ModelListViewModel()
    {
        Nodes = new ObservableCollection<ModelNode>();
    }

    public void AddNode(int id, string name)
    {
        Nodes.Add(new ModelNode(id, name, node => {
            MessageBus.Current.SendMessage(new ModelRemoveMsg(node.Id));
            if (SelectedNode == node) SelectedNode = null;
            Nodes.Remove(node);
        }));
    }

    ModelNode? _sel_node = null;
    public ModelNode? SelectedNode { 
        get { return _sel_node; } 
        set { 
            this.RaiseAndSetIfChanged(ref _sel_node, value);
        } 
    }

    public void SelectNode(uint id)
    {
        for (int i = 0; i < Nodes.Count; i++) 
        {
            if (Nodes[i].Id == id) {
                SelectedNode = Nodes[i];
                return;
            }
        }
        SelectedNode = null;
    }
}
